#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace GakuActors {
// A local dihedral constraint on the welded solver surface. Index by
// original positions, not by render corners, materials or bone names.
struct ExternalSkirtBend {
    using P=RigPoint;
    using Key=std::array<uint32_t,2>;
    struct Hinge {uint32_t a,b,p,q;float limit,rescue;};
    std::vector<Hinge> hinges;
    std::vector<Key> wide;
    std::vector<P> positions;
    std::vector<unsigned> touched;
    std::vector<float> mobility;

    // Some UV splits differ by one float bit. Only join *connected*
    // corners with the same weighted bones. Independent layers, render
    // indices and texture coordinates stay distinct.
    template<class C>static void sew(C& c){
        std::vector<size_t> root;
        auto parent=[&](size_t i){
            while(i!=root[i])i=root[i]=root[root[i]];
            return i;
        };
        auto similar=[](const RigWeight& a,const RigWeight& b){
            for(int k=0;k<4;++k){
                if(a.weight[k]<=0)continue;
                bool found=false;
                for(int j=0;j<4;++j)if(b.weight[j]>0&&a.index[k]==b.index[j]&&
                    std::abs(a.weight[k]-b.weight[j])<=1.e-6f)found=true;
                if(!found)return false;
            }
            return true;
        };
        for(auto f:c.faces)for(int k=0;k<3;++k){
            auto a=f[k],b=f[(k+1)%3];
            if(a==b)continue;
            const auto& u=c.cloth[a];const auto& v=c.cloth[b];
            auto d=C::sub(u.rest,v.rest);
            if(!(C::dot(d,d)<=2.5e-13f)||!similar(u.w,v.w)||!similar(v.w,u.w))continue;
            if(root.empty()){
                root.resize(c.cloth.size());
                for(size_t j=0;j<root.size();++j)root[j]=j;
            }
            a=parent(a);b=parent(b);
            root[std::max(a,b)]=std::min(a,b);
        }
        if(root.empty())return;
        size_t count=0;
        for(size_t i=0;i<root.size();++i){
            if(root[i]==i){
                if(count<i)c.cloth[count]=c.cloth[i];
                root[i]=count++;
            }else root[i]=root[root[i]];
        }
        c.cloth.resize(count);
        for(auto& part:c.parts)for(auto& l:part.links)l.second=root[l.second];
        for(auto& f:c.faces)for(auto& i:f)i=root[i];
        std::erase_if(c.faces,[](auto f){return f[0]==f[1]||f[0]==f[2]||f[1]==f[2];});
    }

    template<class C>void prepare(const C& c,float allowance=.24f){
        *this={};
        if(c.cloth.size()>=UINT32_MAX)return;
        // Shared seams, duplicate faces and non-manifold edges must not
        // couple distinct panels. Only two different opposite corners.
        struct Pair {uint32_t p=UINT32_MAX,q=UINT32_MAX;};
        std::map<Key,Pair> edges;
        for(auto f:c.faces)for(int k=0;k<3;++k){
            auto a=uint32_t(f[k]),b=uint32_t(f[(k+1)%3]),p=uint32_t(f[(k+2)%3]);
            if(a==b||a==p||p==b)continue;
            auto span=C::sub(c.cloth[a].rest,c.cloth[b].rest);
            // Keep edges sharing the upper thigh attachment out of this
            // projection. Their neighbouring waistband is not free to move.
            float top=std::max(c.cloth[a].rest[1],c.cloth[b].rest[1]);
            if(top<c.center[1]-.18f&&C::dot(span,span)>=.07f*.07f)
                wide.push_back({a,b});
            auto& e=edges[{std::min(a,b),std::max(a,b)}];
            if(e.p==UINT32_MAX)e.p=p;
            else if(e.p!=p){
                if(e.q==UINT32_MAX)e.q=p;
                else if(e.q!=p)e.q=e.p;
            }
        }
        for(auto [ids,op]:edges){
            auto [a,b]=ids;auto [p,q]=op;
            if(q==UINT32_MAX||p==q)continue;
            auto pivot=c.cloth[a].rest;
            auto u=C::sub(c.cloth[b].rest,pivot);
            auto n=C::cross(u,C::sub(c.cloth[p].rest,pivot));
            auto m=C::cross(C::sub(c.cloth[q].rest,pivot),u);
            float length2=C::dot(u,u),nn=C::dot(n,n),mm=C::dot(m,m);
            if(length2<4.e-6f||std::min(nn,mm)<1.e-6f*length2)continue;
            float cosine=C::dot(n,m)/std::sqrt(nn*mm);
            // Leave designed pleats beyond 65 degrees alone. For flatter
            // panels allow about 25 degrees, or 14 past the authored bend.
            // Reopen the solve only for a large residual after contact.
            if(!(cosine>.42262f))continue;
            float rest=std::acos(std::min(1.f,cosine));
            float limit=std::cos(std::max(.43f,rest+allowance));
            hinges.push_back({a,b,p,q,limit,std::cos(std::max(1.05f,rest+.61f))});
        }
        mobility.resize(c.cloth.size(),1.f);
        positions.resize(c.cloth.size());touched.resize(c.cloth.size());
    }

    // A residual fold can run diagonally across a long, thin quad.
    // Share the contact displacement across each short side separately.
    // Averaging all four displacements also pulls the distant end in,
    // so the next length projection can fold the thin face back over.
    template<class C>static bool shareSides(C& c,const Hinge& e){
        auto a=e.a,b=e.b,p=e.p,q=e.q;
        auto span=C::sub(c.posed[a],c.posed[b]);
        const float length2=C::dot(span,span);
        auto nearEnd=[&](uint32_t i,uint32_t j){
            auto side=C::sub(c.posed[i],c.posed[j]);
            return 16.f*C::dot(side,side)<length2;
        };
        if(nearEnd(a,q)&&nearEnd(b,p))std::swap(p,q);
        else if(!nearEnd(a,p)||!nearEnd(b,q))return false;
        c.offset[a]=c.offset[p]=C::mul(C::add(c.offset[a],c.offset[p]),.5f);
        c.offset[b]=c.offset[q]=C::mul(C::add(c.offset[b],c.offset[q]),.5f);
        return true;
    }

    // An altitude bound is weak along the long axis of a broad panel.
    // Limit added strain on those spans in face order, before the second
    // collision solve. Preserve the more displaced end of each contact.
    template<class C>void limitSpan(C& c)const{
        if(hinges.empty())return;
        const float unit2=c.scale*c.scale;
        for(auto [i,j]:wide){
            auto dp=C::sub(c.posed[i],c.posed[j]);
            float base=C::dot(dp,dp);
            auto e=C::add(dp,C::sub(c.offset[i],c.offset[j]));
            float now=C::dot(e,e);
            float reach=1.2f*std::max(.07f*.07f*unit2,base)+.05f*.05f*unit2;
            if(now<=reach)continue;
            auto d=C::mul(e,1-std::sqrt(reach/now));
            auto a=C::dot(c.offset[i],c.offset[i]),b=C::dot(c.offset[j],c.offset[j]);
            // Swap load continuously as contact travels across the span.
            float t=a/std::max(a+b,1.e-12f);
            t=t*t*(3-2*t);
            c.offset[j]=C::add(c.offset[j],C::mul(d,t));
            c.offset[i]=C::sub(c.offset[i],C::mul(d,1-t));
        }
    }

    // A cached hull can revisit just the neighbourhood changed by this
    // solve. The reference implementation exposes only complete sweeps.
    template<class C>void contacts(C& c,float margin){
        if(c.body.empty())return;
        if constexpr(requires { typename C::Visit; })
            c.separate(true,margin,{touched.data(),1,1});
        else c.separate(true,margin);
    }
    template<class C>bool winding(C& c,unsigned step){
        if constexpr(requires { typename C::Visit; })
            return c.orient(nullptr,{touched.data(),1,step});
        else if constexpr(requires { c.orient(); })return c.orient();
        else return false; // Ornament folds are checked as one patch after solving.
    }

    // Lock the close pair of a skin-collapsed triangle. Its distant
    // tip can still move under the neighbouring panels' bend constraints.
    // With no stable long edge, retain the full lock.
    static void pinSliver(const auto& f,float ab,float ac,float bc,float scale,std::vector<float>& w){
        float longest=std::max({ab,ac,bc});
        float shortEdge=longest>1.e-8f*scale*scale?longest/16.f:0;
        if(ab<shortEdge)w[f[0]]=w[f[1]]=0;
        else if(ac<shortEdge)w[f[0]]=w[f[2]]=0;
        else if(bc<shortEdge)w[f[1]]=w[f[2]]=0;
        else for(auto i:f)w[i]=0;
    }

    template<class C>bool restore(C& c,bool severe=false,bool support=false){
        if(hinges.empty())return false;
        std::fill(touched.begin(),touched.end(),0u);
        auto& x=positions;
        for(size_t i=0;i<x.size();++i)x[i]=C::add(c.posed[i],c.offset[i]);
        bool prepared=false;
        auto prepareMobility=[&](){
            std::fill(mobility.begin(),mobility.end(),1.f);
            // A collapsed strip cannot supply a stable angular gradient.
            // Preserve the short edge shared with its neighbours.
            for(auto f:c.faces){
                auto a=C::sub(c.posed[f[1]],c.posed[f[0]]),b=C::sub(c.posed[f[2]],c.posed[f[0]]);
                auto n=C::cross(a,b);
                auto ab=C::dot(a,a),ac=C::dot(b,b);
                if(C::dot(n,n)<1.e-9f*c.scale*c.scale*std::max(ab,ac)){
                    auto side=C::sub(a,b);
                    pinSliver(f,ab,ac,C::dot(side,side),c.scale,mobility);
                }
            }
            prepared=true;
        };
        bool any=false;
        for(int pass=0;pass<7;++pass){
            bool changed=false;
            const auto previous=unsigned(pass);
            for(const auto& e:hinges){
                auto [a,b,p,q,limit,rescue]=e;
                if(pass&&touched[a]<previous&&touched[b]<previous&&touched[p]<previous&&touched[q]<previous)continue;
                auto axis=C::sub(x[b],x[a]),v=C::sub(x[p],x[a]),w=C::sub(x[q],x[a]);
                auto n=C::cross(axis,v),m=C::cross(w,axis);
                float nn=C::dot(n,n),mm=C::dot(m,m),nm=C::dot(n,m);
                if(nm>0&&nm*nm>=limit*limit*nn*mm)continue;
                float r=C::dot(axis,axis),s2=c.scale*c.scale;
                if(!(r>1.e-8f*s2&&std::min(nn,mm)>2.25e-10f*r*s2))continue;
                float cosine=nm/std::sqrt(nn*mm);
                if(severe&&!pass&&cosine>rescue)continue;
                float delta=std::min(1.05f,(limit-cosine)/std::max(.55f,std::sqrt(std::max(0.f,1-cosine*cosine))));
                if(!(delta>1.e-4f))continue;
                if(!prepared)prepareMobility();
                // Distribute the signed angle change over the edge and
                // both opposing corners. The four gradients sum to zero.
                auto gp=C::mul(n,1/nn),gq=C::mul(m,1/mm);
                auto gb=C::mul(C::add(C::mul(gp,C::dot(axis,v)),C::mul(gq,C::dot(axis,w))),-1/r);
                auto ga=C::mul(C::add(C::add(gp,gq),gb),-1);
                ga=C::mul(ga,mobility[a]);gb=C::mul(gb,mobility[b]);gp=C::mul(gp,mobility[p]);gq=C::mul(gq,mobility[q]);
                float sum=C::dot(ga,ga)+C::dot(gb,gb)+C::dot(gp,gp)+C::dot(gq,gq);
                if(!(sum>0))continue;
                float turn=C::dot(axis,C::cross(n,m));
                // A fold can pass through 180 degrees as a knee rises.
                // Use the posed sign near that ambiguity, for a sound
                // reference or to recover a reversed input face. Do not
                // chase transient winding changes inside this iteration
                // if skinning already folded the panel back on itself.
                if(cosine<-.35f){
                    auto ax=C::sub(c.posed[b],c.posed[a]),vp=C::sub(c.posed[p],c.posed[a]),vq=C::sub(c.posed[q],c.posed[a]);
                    auto n0=C::cross(ax,vp),m0=C::cross(vq,ax);
                    float prior=C::dot(ax,C::cross(n0,m0));
                    bool reversed=!pass&&(C::dot(n,n0)<=0||C::dot(m,m0)<=0);
                    if((cosine<-.9f||C::dot(n0,m0)>0||reversed)&&turn*prior<0&&
                       prior*prior>.01f*C::dot(ax,ax)*C::dot(n0,n0)*C::dot(m0,m0))
                        turn=prior;
                }

                // A skinned sliver can be back-folded before contact. Then
                // bending alone fights the signed area constraint. Remove
                // only the component aimed through a supporting face.
                if(support&&(pass||cosine<rescue)){
                    auto base=C::sub(c.posed[b],c.posed[a]);
                    auto np=C::cross(base,C::sub(c.posed[p],c.posed[a]));
                    auto nq=C::cross(base,C::sub(c.posed[q],c.posed[a]));
                    // Both use a -> b here. A positive dot means the
                    // opposite corners lie on the same side in this pose.
                    if(C::dot(np,nq)>0){
                        auto project=[&](uint32_t i,P arm,P old,float area,P& g){
                            float ref=C::dot(old,old);
                            if(ref<1.e-18f||area>.22f*ref)return;
                            P db=C::cross(arm,old),di=C::cross(old,axis);
                            P da=C::mul(C::add(db,di),-mobility[a]);
                            db=C::mul(db,mobility[b]);di=C::mul(di,mobility[i]);
                            float dir=C::dot(ga,da)+C::dot(gb,db)+C::dot(g,di);
                            float norm=C::dot(da,da)+C::dot(db,db)+C::dot(di,di);
                            if(dir*turn>=0||norm<1.e-24f)return;
                            float d=dir/norm;
                            ga=C::sub(ga,C::mul(da,d));gb=C::sub(gb,C::mul(db,d));
                            g=C::sub(g,C::mul(di,d));
                        };
                        project(p,v,np,C::dot(n,np),gp);
                        project(q,w,nq,-C::dot(m,nq),gq);
                        sum=C::dot(ga,ga)+C::dot(gb,gb)+C::dot(gp,gp)+C::dot(gq,gq);
                        if(!(sum>1.e-6f))continue;
                    }
                }
                float step=std::copysign(.8f*delta/(std::sqrt(r)*sum),turn);

                // Near a singular pinned edge, a very small remaining
                // gradient must not launch a vertex across the garment.
                float maxMove2=std::min({nn/r,mm/r,r});
                auto shift=[&](uint32_t i,P grad){
                    float move2=C::dot(grad,grad)*step*step;
                    if(move2>maxMove2)grad=C::mul(grad,std::sqrt(maxMove2/move2));
                    c.offset[i]=C::add(c.offset[i],C::mul(grad,step));
                    x[i]=C::add(c.posed[i],c.offset[i]);
                    touched[i]=unsigned(pass+1);
                };
                shift(a,ga);shift(b,gb);shift(p,gp);shift(q,gq);
                changed=any=true;
            }
            if(!changed)break;
            if((pass==1||pass==3||pass==5)&&winding(c,unsigned(pass+1))){
                for(size_t i=0;i<x.size();++i)x[i]=C::add(c.posed[i],c.offset[i]);
            }
        }
        return any;
    }
};
}
