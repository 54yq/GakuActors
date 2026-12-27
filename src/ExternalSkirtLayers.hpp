#pragma once
#include "ExternalFbx.hpp"
#include "ExternalSkirtBend.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <vector>

namespace GakuActors {
// Two successive flounces can face the same way. They are independent
// panels, not the front and back of one sheet (ExternalCloth::layers).
struct ExternalSkirtLayers {
    using P=RigPoint;
    using Face=std::array<size_t,3>;
    struct Side {Face ids;P normal,lo,hi;};
    struct Pair {size_t over,under;};
    ExternalSkirtBend bend;
    std::vector<Side> sides;
    std::vector<Pair> pairs;
    std::vector<size_t> nodes;
    std::vector<P> position,push,initial;
    std::vector<std::pair<size_t,size_t>> edges;
    std::vector<size_t> lining;
    std::vector<bool> affected;

    static P sub(P a,P b){for(int i=0;i<3;++i)a[i]-=b[i];return a;}
    static P add(P a,P b){for(int i=0;i<3;++i)a[i]+=b[i];return a;}
    static P mul(P a,float s){for(auto& x:a)x*=s;return a;}
    static float dot(P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
    static P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
    static P unit(P v){return mul(v,1/std::sqrt(std::max(dot(v,v),1.e-20f)));}
    static bool boxesNear(const Side& a,const Side& b,float radius){
        for(int k=0;k<3;++k)
            if(a.lo[k]-b.hi[k]>radius||b.lo[k]-a.hi[k]>radius)return false;
        return true;
    }
    void update(Side& s)const{
        auto [a,b,c]=s.ids;
        s.normal=unit(cross(sub(position[b],position[a]),sub(position[c],position[a])));
        for(int k=0;k<3;++k){
            s.lo[k]=std::min({position[a][k],position[b][k],position[c][k]});
            s.hi[k]=std::max({position[a][k],position[b][k],position[c][k]});
        }
    }
    // Confirm the authored ordering with radial rays across the whole
    // skirt. A local overlap at one bow or fold is insufficient.
    bool ordered(const std::vector<Side>& over,const std::vector<Side>& under,P center)const{
        unsigned sectors=0;
        for(const auto& a:over){
            auto [i,j,k]=a.ids;
            auto p=mul(add(position[i],add(position[j],position[k])),1.f/3);
            auto dir=sub(p,center);dir[1]=0;dir=unit(dir);
            for(const auto& b:under){
                if(!boxesNear(a,b,.05f))continue;
                auto [x,y,z]=b.ids;
                auto u=sub(position[y],position[x]),v=sub(position[z],position[x]);
                auto h=sub(p,position[x]),r=cross(dir,v),s=cross(h,u);
                float det=dot(u,r);
                if(std::abs(det)<1.e-9f)continue;
                float t=dot(h,r)/det,w=dot(dir,s)/det;
                if(t<0||w<0||t+w>1)continue;
                float gap=-dot(v,s)/det;
                if(std::abs(gap)>.05f)continue;
                if(gap<.002f)return false;
                int sector=int(std::round(std::atan2(dir[2],dir[0])*8/6.2831853f));
                sectors|=1u<<((sector+8)%8);
            }
        }
        return sectors==255;
    }

    template<class C>void prepare(const ExternalRig& rig,const C& c){
        *this={};
        if(rig.profile=="PMX")return;
        bend.prepare(c);
        position.resize(c.cloth.size());
        for(size_t i=0;i<position.size();++i)position[i]=c.cloth[i].rest;
        struct Panel {std::vector<Side> faces;float bottom=1.e6f,top=-1.e6f,facing{};};
        for(size_t p=0;p<rig.parts.size();++p){
            const auto& src=rig.parts[p];
            if(c.parts[p].links.empty()||src.uv.size()!=src.vertices.size()||
               src.normals.size()!=src.vertices.size())continue;
            // FBX render corners are expanded. Weld only within UV charts,
            // so a sewn edge connecting a cover to its back stays a seam.
            std::vector<size_t> id(src.vertices.size(),SIZE_MAX),parent;
            for(auto [j,i]:c.parts[p].links)id[j]=i;
            std::map<std::pair<size_t,std::array<float,2>>,size_t> chart;
            std::vector<Side> all;
            auto root=[&](size_t i){
                while(parent[i]!=i)i=parent[i]=parent[parent[i]];
                return i;
            };
            for(size_t j=2;j<src.triangles.size();j+=3){
                auto a=src.triangles[j-2],b=src.triangles[j-1],d=src.triangles[j];
                Face f{id[a],id[b],id[d]};
                if(f[0]==SIZE_MAX||f[1]==SIZE_MAX||f[2]==SIZE_MAX)continue;
                Side s{f};update(s);
                if(dot(s.normal,src.normals[a])<0){std::swap(s.ids[1],s.ids[2]);s.normal=mul(s.normal,-1);}
                size_t next=all.size();
                all.push_back(s);
                parent.push_back(next);
                for(int corner:{a,b,d}){
                    auto [it,fresh]=chart.emplace(std::make_pair(id[corner],src.uv[corner]),next);
                    if(!fresh)parent[root(it->second)]=next;
                }
            }
            std::map<size_t,Panel> panels;
            for(size_t j=0;j<all.size();++j){
                const auto& s=all[j];
                auto& sheet=panels[root(j)];
                sheet.faces.push_back(s);
                sheet.bottom=std::min(sheet.bottom,s.lo[1]);
                sheet.top=std::max(sheet.top,s.hi[1]);
                P radial{};
                for(auto i:s.ids)radial=add(radial,sub(position[i],c.center));
                radial[1]=0;
                sheet.facing+=dot(unit(radial),s.normal);
            }
            std::erase_if(panels,[](const auto& item){
                const auto& a=item.second;
                return a.faces.size()<16||a.top-a.bottom<.035f||a.facing<.6f*a.faces.size();
            });
            for(auto& [i,a]:panels)for(auto& [j,b]:panels){
                if(a.bottom<b.bottom+.02f||a.top<b.top+.01f||b.top<a.bottom+.01f)continue;
                if(!ordered(a.faces,b.faces,c.center))continue;
                size_t start=sides.size(),split=start+a.faces.size();
                sides.insert(sides.end(),a.faces.begin(),a.faces.end());
                sides.insert(sides.end(),b.faces.begin(),b.faces.end());
                for(size_t x=start;x<split;++x)for(size_t y=split;y<sides.size();++y)
                    if(boxesNear(sides[x],sides[y],.05f))pairs.push_back({x,y});
            }
        }
        if(pairs.empty()){position.clear();sides.clear();return;}
        std::vector<bool> active(position.size()),cover(position.size()),inner(position.size());
        for(auto [x,y]:pairs){
            for(auto i:sides[x].ids)cover[i]=true;
            for(auto i:sides[y].ids)inner[i]=true;
        }
        for(const auto& side:sides)for(auto i:side.ids)active[i]=true;
        // Carry the correction across seams and short edges to avoid
        // stretching a small pleat beside a strongly displaced panel.
        std::set<std::pair<size_t,size_t>> seen;
        for(int ring=0;ring<2;++ring){
            auto next=cover;
            for(auto f:c.faces)for(int k=0;k<3;++k){
                size_t i=f[k],j=f[(k+1)%3];
                if((!cover[i]&&!cover[j])||inner[i]||inner[j])continue;
                auto edge=std::minmax(i,j);
                if(seen.insert(edge).second)edges.push_back(edge);
                active[i]=active[j]=next[i]=next[j]=true;
            }
            cover.swap(next);
        }
        for(size_t i=0;i<position.size();++i)if(active[i])nodes.push_back(i);
        for(size_t i=0;i<c.layers.size();++i)
            if(cover[c.layers[i].inner])lining.push_back(i);
        affected=std::move(cover);
        push.resize(position.size());
        initial.resize(position.size());
    }

    // Clip the cover against the three side planes of the inner triangle's
    // prism. Gap is affine on the overlap polygon. Testing its vertices also
    // catches edge-edge intersections missed by vertex-only constraints.
    float gap(const Side& a,const Side& b)const{
        auto positive=[&](size_t i){return dot(b.normal,sub(position[i],position[b.ids[0]]))>=0;};
        if(positive(a.ids[0])&&positive(a.ids[1])&&positive(a.ids[2]))return 0;
        P polygon[2][10];
        for(int k=0;k<3;++k)polygon[0][k]=position[a.ids[k]];
        int count=3;
        for(int k=0;k<3;++k){
            auto origin=position[b.ids[k]];
            auto axis=cross(b.normal,sub(position[b.ids[(k+1)%3]],origin));
            const auto& src=polygon[k%2];auto& dst=polygon[(k+1)%2];
            int kept=0;
            auto p=src[count-1];float u=dot(sub(p,origin),axis);
            for(int i=0;i<count;++i){
                auto q=src[i];float v=dot(sub(q,origin),axis);
                if((u<0)!=(v<0))dst[kept++]=add(p,mul(sub(q,p),u/(u-v)));
                if(v>=0)dst[kept++]=q;
                p=q;u=v;
            }
            if(!kept)return 1.e6f;
            count=kept;
        }
        float result=1.e6f;
        for(int k=0;k<count;++k)
            result=std::min(result,dot(b.normal,sub(polygon[1][k],position[b.ids[0]])));
        return result;
    }
    template<class C>bool repair(C& c){
        auto settle=[&](float margin,int iterations){
            if(!bend.restore(c))return false;
            bend.contacts(c,margin);
            c.preserveLayers();c.repairLining();
            for(int i=0;i<iterations;++i)if(!c.orient())break;
            c.repairLining();
            return true;
        };
        bool moved=settle(.0017f,6);
        if(pairs.empty()||!order(c))return moved;
        // A raised flounce can itself be bent by its lining.
        if(settle(.0013f,4))order(c);
        return true;
    }
    template<class C>bool order(C& c){
        bool moved=false;
        for(auto i:nodes)initial[i]=c.offset[i];
        float maximum=.048f*c.scale;
        for(int pass=0;pass<7;++pass){
            for(auto i:nodes){position[i]=add(c.posed[i],c.offset[i]);push[i]={};}
            for(auto& side:sides)update(side);
            bool contact=false;
            for(auto [x,y]:pairs){
                const auto& a=sides[x];const auto& b=sides[y];
                if(!boxesNear(a,b,.03f*c.scale)||dot(a.normal,b.normal)<.1f)continue;
                float depth=-gap(a,b);
                if(!(depth>0&&depth<.05f*c.scale))continue;
                auto shift=mul(b.normal,depth+std::clamp(depth,.00005f*c.scale,.0016f*c.scale));
                for(auto i:a.ids)if(dot(shift,shift)>dot(push[i],push[i]))push[i]=shift;
                contact=true;
            }
            if(!contact)break;
            for(auto i:nodes){
                auto move=add(sub(c.offset[i],initial[i]),push[i]);
                if(dot(move,move)>maximum*maximum)move=mul(unit(move),maximum);
                push[i]=move;
            }
            for(int sweep=0;sweep<2;++sweep)for(auto [i,j]:edges){
                auto d=sub(push[i],push[j]),v=sub(c.posed[i],c.posed[j]);
                float limit=.25f*dot(v,v),length=dot(d,d);
                if(length<=limit)continue;
                if(dot(push[i],push[i])<dot(push[j],push[j]))std::swap(i,j);
                push[j]=add(push[i],mul(sub(push[j],push[i]),std::sqrt(limit/length)));
            }
            // Neighbouring corrections can stretch a short edge after
            // its first visit. Bound the actual edge including body
            // contact, leaving room for the final winding repair.
            constexpr float maxStretch=2.15f;
            for(int sweep=0;sweep<3;++sweep){
                bool changed=false;
                for(auto [i,j]:edges){
                    auto v=sub(c.posed[i],c.posed[j]);
                    auto d=add(v,add(sub(initial[i],initial[j]),sub(push[i],push[j])));
                    float limit=maxStretch*maxStretch*std::max(dot(v,v),.000025f*c.scale*c.scale);
                    float length=dot(d,d);
                    if(length<=limit)continue;
                    auto shift=mul(d,1-std::sqrt(limit/length));
                    if(dot(push[i],push[i])<dot(push[j],push[j]))push[i]=sub(push[i],shift);
                    else push[j]=add(push[j],shift);
                    changed=true;
                }
                // A sewn backing may also be the inside of a thin pair.
                // Its cover may already be moving in this same sweep.
                for(auto index:lining){
                    auto [i,j,normal]=c.layers[index];
                    auto& m=c.blend[j];
                    auto axis=unit(sub(C::point(m,normal),C::col(m,12)));
                    auto other=affected[j]?add(initial[j],push[j]):c.offset[j];
                    auto delta=sub(add(c.posed[j],other),add(c.posed[i],initial[i]));
                    float excess=dot(push[i],axis)-std::max(0.f,.8f*dot(delta,axis));
                    if(excess>0){push[i]=sub(push[i],mul(axis,excess));changed=true;}
                }
                if(!changed)break;
            }
            for(auto i:nodes)c.offset[i]=add(initial[i],push[i]);
            moved=true;
        }
        return moved;
    }
};
}
