#pragma once
#include "ExternalFbx.hpp"
#include "ExternalSkirtBend.hpp"
#include <cstdint>
#include <algorithm>
#include <cmath>
namespace GakuActors {
// One-way contact from hanging waist ornaments onto the final skirt.
// All motion is solved in the carrier's hip frame. Only the ornament
// offsets are written here, never the leg samples or the underlying skirt.
struct ExternalDrapeMath {
    using P=RigPoint;
    using Face=std::array<size_t,3>;
    static P sub(P a,P b){for(int k=0;k<3;k++)a[k]-=b[k];return a;}
    static P add(P a,P b){for(int k=0;k<3;k++)a[k]+=b[k];return a;}
    static P mul(P a,float s){for(auto& v:a)v*=s;return a;}
    static float dot(P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
    static P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
    static P unit(P a){return mul(a,1/std::sqrt(std::max(1.e-12f,dot(a,a))));}
};
struct ExternalDrape : ExternalDrapeMath {
    struct Flex : ExternalDrapeMath {
        struct Vertex{P rest;};
        std::vector<Vertex> cloth;
        std::vector<Face> faces;
        std::vector<P> posed,offset;
        ExternalSkirtBend bend;
        static constexpr float scale=1.f;
        P center{};
        void setup(const std::vector<P>& points,const std::vector<Face>& triangles){
            for(auto p:points)cloth.push_back({p});
            faces=triangles;
            // The arc already supplies curvature. Aim closer to the rest
            // angle on coarse triangles during the emergency projection.
            bend.prepare(*this,.05f);
            posed.resize(points.size());offset.resize(points.size());
            std::vector<Vertex>{}.swap(cloth);
        }
        // Reject a local correction that reverses the coarse surface.
        bool reversed()const{
            for(auto f:faces){
                auto [a,b,d]=f;
                auto u=sub(posed[b],posed[a]),v=sub(posed[d],posed[a]);
                auto n=cross(u,v);
                auto x=add(u,sub(offset[b],offset[a])),y=add(v,sub(offset[d],offset[a]));
                if(dot(cross(x,y),n)<0)return true;
            }
            return false;
        }
        bool relax(std::vector<P>& points,size_t start){
            if(bend.hinges.empty())return false;
            for(size_t i=0;i<posed.size();++i)posed[i]=points[start+i];
            std::fill(offset.begin(),offset.end(),P{});
            if(!bend.restore(*this,true)||reversed())return false;
            for(size_t i=0;i<posed.size();++i)points[start+i]=add(posed[i],offset[i]);
            return true;
        }
    };
    struct Mark {size_t part,corner,vertex;};
    struct Branch {size_t first,last,next,other;};
    static constexpr int Steps=14;
    // Distance in carrier metres, rotation in radians. Keep the extra
    // curvature below the starting slope to avoid a crease at full lift.
    static constexpr float MaxBend=1.2f,Spread=.88f,CompactShift=.08f,LongShift=.11f;
    struct Part {
        Flex flex;
        std::array<float,Steps> profile{};
        std::vector<Face> faces;
        std::vector<size_t> nodes;
        std::vector<unsigned char> outer;
        std::vector<size_t> pins;
        std::vector<Branch> tree;
        struct Stencil {size_t vertex,first,end;};
        std::vector<Stencil> relaxed;
        std::vector<std::pair<int,float>> weights;
        size_t branch{};
        bool overlay{},clasp{};
        struct Anchor{size_t id;float w,u,v;};
        std::vector<Anchor> anchors;
        P center{};
        P anchor{},right{},along{},normal{};
        float angle{},peak{},drop{},support{},radius{};
        bool compact=false;float shift{},gradient{};
        size_t changed{};
        P project(P p)const{
            p=sub(p,anchor);
            return {dot(right,p),dot(along,p),dot(normal,p)};
        }
    };
    std::vector<Part> ribbons;
    size_t boundary{},surfaceEnd{};
    std::vector<size_t> sourceBranch;
    std::vector<Face> topFaces,overlayRim;
    struct Candidate {
        std::map<P,size_t> weld;
        std::vector<P> rest;
        std::vector<RigWeight> skin;
        std::vector<float> mass;
        std::vector<Face> faces;
        std::vector<Mark> links;
        std::set<std::pair<size_t,size_t>> pins;
    };
    // Look through the garment in bind space. Only consider the same side
    // of the body. A nearby attachment over one pleat is not sufficient.
    template<class C>float bindClearance(P p,const C& c,size_t branch,bool overlay=false)const{
        auto d=sub(p,c.center);d[1]=0;
        float radius=std::sqrt(dot(d,d));
        if(radius<.045f)return 1.e3f;
        d=mul(d,1/radius);
        float best=1.e3f;
        for(const auto* list:{&c.faces,&topFaces,&overlayRim})if(overlay||list!=&overlayRim)for(const auto& f:*list){
            if(sourceBranch[f[0]]==branch&&sourceBranch[f[1]]==branch&&sourceBranch[f[2]]==branch)continue;
            auto a=c.cloth[f[0]].rest,b=c.cloth[f[1]].rest,h=c.cloth[f[2]].rest;
            if((a[1]<p[1]&&b[1]<p[1]&&h[1]<p[1])||(a[1]>p[1]&&b[1]>p[1]&&h[1]>p[1]))continue;
            auto u=sub(b,a),v=sub(h,a),r=cross(d,v);
            float det=dot(u,r);
            if(std::abs(det)<1.e-10f)continue;
            auto w=sub(p,a),s=cross(w,u);
            float x=dot(w,r)/det,y=dot(d,s)/det;
            if(x<-.0001f||y<-.0001f||x+y>1.0001f)continue;
            float t=-dot(v,s)/det;
            if(t<radius-.018f)best=std::min(best,t);
        }
        return best;
    }

    // A belt end stitched into the waistband may have triangles crossing
    // the rigid rim in the exported pose. Do not pry open that joint.
    template<class C>bool sewn(const C& c,Face f)const{
        auto p=[&](size_t i){return c.cloth[i].rest;};
        auto crosses=[&](Face a,Face b){
            auto v=p(b[0]),x=sub(p(b[1]),v),y=sub(p(b[2]),v);
            for(int k=0;k<3;++k){
                auto m=p(a[k]),e=sub(p(a[(k+1)%3]),m);
                auto r=cross(e,y),s=sub(m,v),t=cross(s,x);
                float d=dot(x,r);
                if(std::abs(d)<1.e-12f)continue;
                float u=dot(s,r)/d,w=dot(e,t)/d,h=dot(y,t)/d;
                if(std::min({u,w,1-u-w,h,1-h})>1.e-5f)return true;
            }
            return false;
        };
        for(auto g:topFaces)if(crosses(f,g)||crosses(g,f))return true;
        return false;
    }
    template<class C>void buildRim(const ExternalRig& rig,const RigPlan& plan,C& c,const RigDrapes& marks,const auto& pieces){
        // A skirt stops taking leg impulses above the waist band, but
        // the rigid edge is still a real surface behind ornaments.
        std::map<P,size_t> rim;
        for(size_t pi=0;pi<rig.parts.size();++pi){
            const auto& src=rig.parts[pi];
            std::vector<size_t> ids(src.vertices.size(),SIZE_MAX);
            for(auto [j,i]:c.parts[pi].links)ids[j]=i;
            for(size_t j=2;j<src.triangles.size();j+=3){
                Face f{size_t(src.triangles[j-2]),size_t(src.triangles[j-1]),size_t(src.triangles[j])};
                if(ids[f[0]]!=SIZE_MAX&&ids[f[1]]!=SIZE_MAX&&ids[f[2]]!=SIZE_MAX)continue;
                if(std::any_of(f.begin(),f.end(),[&](size_t i){return pieces[pi].owns(i);}))continue;
                bool seam=false;
                for(auto i:f)if(marks.border.contains(src.vertices[i]))seam=true;
                // Some waists finish abruptly: one row is fully supported by
                // the pelvis and has no intermediate skirt weight. Include
                // triangles connecting it to an actual moving skirt row.
                bool extra=false;
                if(!seam&&!marks.overlays.empty()){
                    bool support=false,connected=true;
                    for(auto i:f)if(ids[i]!=SIZE_MAX)support=true;
                    else{
                        auto& w=src.skin[i];
                        for(int k=0;k<4;++k)if(w.weight[k]>0){
                            const auto& bone=plan.targets.at(w.index[k]);
                            if(bone!="Hips"&&!bone.starts_with("Spine"))connected=false;
                        }
                    }
                    extra=support&&connected;
                    seam=extra;
                }
                if(seam){
                    if(std::any_of(f.begin(),f.end(),[&](size_t i){return marks.ornaments.contains(src.vertices[i]);}))continue;
                }else if(!std::all_of(f.begin(),f.end(),[&](size_t i){return ids[i]!=SIZE_MAX||
                    (src.vertices[i][1]>c.center[1]+.09f&&plan.panels.contains(src.vertices[i]));}))continue;
                for(auto& i:f){
                    if(ids[i]!=SIZE_MAX){i=ids[i];continue;}
                    auto [it,added]=rim.emplace(src.vertices[i],c.cloth.size());
                    if(added)c.cloth.push_back({src.vertices[i],src.skin[i]});
                    i=it->second;
                }
                (extra?overlayRim:topFaces).push_back(f);
            }
        }
        surfaceEnd=c.cloth.size();
        // A thin, partly skirt-weighted transparent overlay can have the
        // same original owner. It cannot support its own hanging branch.
        sourceBranch.assign(surfaceEnd,SIZE_MAX);
        for(size_t i=0;i<surfaceEnd;++i){
            auto p=c.cloth[i].rest;
            auto it=marks.ornaments.find(p);
            if(it!=marks.ornaments.end()&&!plan.panels.contains(p))sourceBranch[i]=it->second.first;
        }
    }
    // A carrier can lend a moving skirt bone to the end of a belt.
    // Decide ownership from the original branch and the complete welded
    // component before looking at that borrowed bone.
    struct Piece {
        std::vector<size_t> tags;
        std::vector<float> mass;
        std::vector<bool> exclusive;
        bool owns(size_t j)const{return !exclusive.empty()&&exclusive[j];}
    };
    using Pieces=std::vector<Piece>;
    static bool supported(const RigWeight& w,const RigPlan& plan){
        float support=0;
        for(int k=0;k<4;++k)if(w.weight[k]>0){
            const auto& key=plan.targets.at(w.index[k]);
            if(key=="Hips"||key.starts_with("Spine")||key.find("Cloth")!=std::string::npos||
               key.find("Skirt")!=std::string::npos||key.find("Jacket")!=std::string::npos)support+=w.weight[k];
        }
        return support>=.49f;
    }
    static Piece classify(const ExternalPart& src,const RigPlan& plan){
        const auto& marks=plan.drapes;
        Piece piece;
        if(src.attachment!=ExternalPart::Attachment::None||marks.ornaments.empty())return piece;
        const auto count=src.vertices.size();
        auto& tags=piece.tags;auto& mass=piece.mass;
        for(size_t j=0;j<count;++j){
            auto it=marks.ornaments.find(src.vertices[j]);
            if(it==marks.ornaments.end())continue;
            if(tags.empty()){tags.assign(count,SIZE_MAX);mass.resize(count);}
            tags[j]=it->second.first;mass[j]=it->second.second;
        }
        if(tags.empty())return piece;
        std::vector<size_t> parent(count);
        std::map<P,size_t> welded;
        auto root=[&](size_t j){
            while(parent[j]!=j){parent[j]=parent[parent[j]];j=parent[j];}
            return j;
        };
        for(size_t j=0;j<count;++j)parent[j]=welded.try_emplace(src.vertices[j],j).first->second;
        for(size_t j=2;j<src.triangles.size();j+=3){
            auto a=root(src.triangles[j]);
            parent[root(src.triangles[j-1])]=a;
            parent[root(src.triangles[j-2])]=a;
        }
        struct Island {
            size_t count{},active{},panel{},branch=SIZE_MAX,overlay{};
            std::map<size_t,float> used;
            float best=0;
            bool mixed{},take{},ignore{},shell{};
            std::map<std::pair<size_t,size_t>,unsigned> edges;
        };
        std::map<size_t,Island> islands;
        for(auto& [p,i]:welded){
            auto& t=islands[root(i)];++t.count;
            if(!supported(src.skin.at(i),plan))t.mixed=true;
            if(marks.overlays.contains(tags[i]))++t.overlay;
            else if(plan.panels.contains(p)){++t.panel;continue;}
            if(tags[i]==SIZE_MAX)continue;
            ++t.active;
            float f=t.used[tags[i]]+=mass[i];
            if(f>t.best||t.branch==SIZE_MAX){t.best=f;t.branch=tags[i];}
        }
        for(auto& [k,t]:islands)if(t.active){
            // A tagged overlay can borrow panel weights along its edge.
            // Isolated knots need every welded point on one source branch.
            bool cover=(t.overlay==t.count||(t.overlay*2>=t.count&&t.best*5>=t.count))&&t.used.size()==1;
            t.take=!t.mixed&&((t.panel==0&&t.active*4>=t.count)||cover);
            t.ignore=!cover&&t.active*8<t.count&&t.best<4;
            // A closed ornament may borrow skirt weights along a tiny
            // part of its rim. Do not pin those corners to a second solver.
            t.shell=!t.mixed&&t.panel&&t.panel*20<=t.count&&t.active*2>=t.count&&t.best*4>=t.count;
        }
        if(std::any_of(islands.begin(),islands.end(),[](const auto& item){return item.second.shell;})){
            for(size_t j=0;j+2<src.triangles.size();j+=3){
                auto& t=islands.at(root(src.triangles[j]));
                if(!t.shell)continue;
                for(int k=0;k<3;++k){
                    auto a=welded.at(src.vertices[src.triangles[j+k]]);
                    auto b=welded.at(src.vertices[src.triangles[j+(k+1)%3]]);
                    if(a==b||++t.edges[std::minmax(a,b)]>2){t.shell=false;break;}
                }
            }
            for(auto& [k,t]:islands)if(t.shell&&!t.edges.empty())
                t.take=std::all_of(t.edges.begin(),t.edges.end(),[](const auto& e){return e.second==2;});
        }
        piece.exclusive.resize(count);
        for(size_t j=0;j<count;++j){
            auto& t=islands.at(root(j));
            if(t.ignore){tags[j]=SIZE_MAX;mass[j]=0;}
            else if(t.take){tags[j]=t.branch;piece.exclusive[j]=true;}
        }
        return piece;
    }
    template<class C>auto gather(const ExternalRig& rig,const RigPlan& plan,const C& c,Pieces& pieces)const{
        std::map<size_t,Candidate> candidates;
        std::vector<bool> structural(c.cloth.size());
        for(const auto* list:{&c.faces,&topFaces})for(const auto& f:*list)for(auto i:f)structural[i]=true;
        for(auto& pair:c.layers)structural[pair.inner]=structural[pair.outer]=true;
        for(size_t pi=0;pi<rig.parts.size();++pi){
            auto& piece=pieces[pi];
            if(piece.tags.empty())continue;
            const auto& src=rig.parts[pi];
            auto& tags=piece.tags;auto& mass=piece.mass;
            std::vector<bool> occupied(src.vertices.size());
            std::vector<size_t> joints(src.vertices.size(),SIZE_MAX);
            for(auto [j,i]:c.parts[pi].links){
                occupied[j]=structural[i]||tags[j]!=SIZE_MAX;
                if(occupied[j]){tags[j]=SIZE_MAX;joints[j]=i;}
            }
            // Only a unique adjacent branch may extend to an unweighted
            // seam. A point in the actual supporting surface stays there.
            std::map<P,size_t> anchors;
            for(size_t j=2;j<src.triangles.size();j+=3){
                auto i0=src.triangles[j-2],i1=src.triangles[j-1],i2=src.triangles[j];
                size_t tag=std::min({tags[i0],tags[i1],tags[i2]});
                if(tag==SIZE_MAX)continue;
                for(auto i:{i0,i1,i2})if(tags[i]==SIZE_MAX&&!occupied[i]){
                    auto [it,added]=anchors.emplace(src.vertices[i],tag);
                    if(!added&&it->second!=tag)it->second=SIZE_MAX;
                }
            }
            std::vector<size_t> ids(src.vertices.size(),SIZE_MAX);
            for(size_t j=0;j<src.vertices.size();++j){
                if(occupied[j])continue;
                if(tags[j]==SIZE_MAX){
                    auto it=anchors.find(src.vertices[j]);
                    if(it==anchors.end()||it->second==SIZE_MAX)continue;
                    tags[j]=it->second;
                }
                const auto& w=src.skin[j];
                if(!supported(w,plan))continue;
                auto& z=candidates[tags[j]];
                auto [it,first]=z.weld.emplace(src.vertices[j],z.rest.size());
                if(first){
                    z.rest.push_back(src.vertices[j]);z.skin.push_back(w);z.mass.push_back(mass[j]);
                }
                ids[j]=it->second;z.links.push_back({pi,j,it->second});
            }
            for(size_t j=2;j<src.triangles.size();j+=3){
                auto a=src.triangles[j-2],b=src.triangles[j-1],d=src.triangles[j];
                for(auto i:{a,b,d})if(joints[i]<boundary)for(auto k:{a,b,d})
                    if(ids[k]!=SIZE_MAX)candidates.at(tags[k]).pins.emplace(joints[i],ids[k]);
                if(ids[a]==SIZE_MAX||ids[b]==SIZE_MAX||ids[d]==SIZE_MAX||
                    tags[a]!=tags[b]||tags[a]!=tags[d])continue;
                candidates.at(tags[a]).faces.push_back({ids[a],ids[b],ids[d]});
            }
        }
        return candidates;
    }
    // Cap the weight gradient on a short patch around edges which can
    // magnify joint motion several times over their bind length. Compute
    // an alternate palette once. Do not rewrite mesh weights or animation.
    static void fitWeights(Part& r,const Candidate& q,size_t start){
        std::vector<float> severity(q.rest.size());
        auto distance=[](const RigWeight& a,const RigWeight& b){
            float same=0;
            for(int k=0;k<4;++k)if(a.weight[k]>0)for(int m=0;m<4;++m)
                if(a.index[k]==b.index[m]&&b.weight[m]>0)same+=std::min(a.weight[k],b.weight[m]);
            return std::max(0.f,1-same);
        };
        float grade=0;
        for(auto f:q.faces)for(int k=0;k<3;++k){
            auto i=f[k],j=f[(k+1)%3];
            auto d=sub(q.rest[i],q.rest[j]);
            float step=distance(q.skin[i],q.skin[j])/std::sqrt(std::max(1.e-6f,dot(d,d)));
            severity[i]=std::max(severity[i],step);severity[j]=std::max(severity[j],step);
            grade=std::max(grade,step);
        }
        r.gradient=grade;
        const float threshold=5.f/std::max(.5f,r.drop);
        if(grade<threshold)return;
        // Fade the correction over the same neighbourhood as the kernel.
        // A short fixed cutoff reintroduced a steep weight gradient on
        // the outer edges of wide bows as the hips turned.
        const float h=r.compact?.075f:std::max(.065f,.75f*r.support);
        constexpr float inner=1.5f,outer=4.f;
        const size_t stride=(q.skin.size()+2047)/2048;
        for(size_t i=0;i<q.skin.size();++i){
            auto w=q.skin[i];
            float risk=0;
            for(size_t j=0;j<q.rest.size();j+=stride)if(severity[j]>=threshold){
                auto d=sub(q.rest[i],q.rest[j]);
                float d2=dot(d,d)/(h*h);
                risk=std::max(risk,std::clamp((outer*outer-d2)/(outer*outer-inner*inner),0.f,1.f));
            }
            if(risk==0)continue;
            std::map<int,float> sum;
            for(size_t j=0;j<q.rest.size();j+=stride){
                auto d=sub(q.rest[i],q.rest[j]);
                float f=dot(d,d)/(2*h*h);
                if(f>10)continue;
                auto v=q.skin[j];
                float g=std::exp(-f);
                for(int k=0;k<4;++k)if(v.weight[k]>0)sum[v.index[k]]+=v.weight[k]*g;
            }
            if(sum.empty())continue;
            if(risk<1){
                float total=0;for(auto [b,v]:sum)total+=v;
                for(int k=0;k<4;k++)if(w.weight[k]>0)sum[w.index[k]]+=total*(1-risk)*w.weight[k]/risk;
            }
            // Keep the entire local blend in this solver. A top-four
            // cutoff can change bones across a single millimetre edge.
            float total=0;for(auto& item:sum)total+=item.second;
            if(total<=1.e-9f)continue;
            bool changed=false;
            for(auto& [bone,mass]:sum){
                mass/=total;
                float old=0;
                for(int k=0;k<4;k++)if(w.index[k]==bone)old+=w.weight[k];
                if(std::abs(mass-old)>1.e-7f)changed=true;
            }
            if(!changed)continue;
            auto begin=r.weights.size();
            for(auto v:sum)r.weights.push_back(v);
            r.relaxed.push_back({start+i,begin,r.weights.size()});
        }
    }
    // Split the strip in bind space. During animation only refit the boxes.
    template<class C>void indexFaces(Part& r,const Candidate& q,const C& c,size_t start){
        auto split=[&](auto& self,size_t first,size_t last)->void{
            size_t k=r.tree.size();r.tree.push_back({first,last,k+1,0});
            if(last-first<=5)return;
            P lo{};lo.fill(1.e5f);P hi{};hi.fill(-1.e5f);
            auto centroid=[&](Face f){
                P v{};for(auto i:f)v=add(v,c.cloth[i].rest);
                return r.project(mul(v,1.f/3));
            };
            for(size_t i=first;i<last;++i){
                auto p=centroid(r.faces[i]);
                for(int j=0;j<3;++j){lo[j]=std::min(lo[j],p[j]);hi[j]=std::max(hi[j],p[j]);}
            }
            auto e=sub(hi,lo);
            int axis=e[0]>e[1]?0:1;
            size_t m=(first+last)/2;
            std::nth_element(r.faces.begin()+first,r.faces.begin()+m,r.faces.begin()+last,[&](Face a,Face b){
                return centroid(a)[axis]<centroid(b)[axis];
            });
            self(self,first,m);
            r.tree[k].other=r.tree.size();
            self(self,m,last);
            r.tree[k].next=r.tree.size();
        };
        split(split,0,r.faces.size());
        for(auto f:r.faces){
            float m0=q.mass[f[0]-start],m1=q.mass[f[1]-start],m2=q.mass[f[2]-start];
            r.outer.push_back(std::min({m0,m1,m2})>=.5f?2:std::max({m0,m1,m2})>=.5f?1:0);
        }
        if(!r.compact)for(size_t j=0;j<r.faces.size();++j)if(r.outer[j]==1&&sewn(c,r.faces[j])){
            for(auto& zone:r.outer)if(zone==1)zone=0;
            break;
        }
    }
    // A panel-mounted bow needs the translation and tilt of the moving
    // cloth under its knot, not just a push away from the leg. Cache a
    // weighted plane fit in bind space. Its tangent derivatives recover
    // rotation without copying the strain of the supporting skirt.
    template<class C>void fitMount(const C& c,Part& r,const Candidate& q,float top,float bottom)const{
        float w=0;
        for(auto p:q.rest){
            float mass=std::exp(-4.f*(top-p[1])/(top-bottom));
            r.center=add(r.center,mul(p,mass));w+=mass;
        }
        r.center=mul(r.center,1.f/w);
        P mean{};float total=0;
        const size_t stride=(q.rest.size()+511)/512;
        for(size_t j=0;j<boundary;++j){
            auto b=c.cloth[j].rest;
            float d=.09f*.09f;
            for(size_t i=0;i<q.rest.size();i+=stride){
                auto x=sub(b,q.rest[i]);d=std::min(d,dot(x,x));
            }
            if(d>=.09f*.09f)continue;
            auto delta=sub(b,r.center);
            float a=std::exp(-d/(.048f*.048f)-dot(delta,delta)/(.135f*.135f));
            r.anchors.push_back({j,a,0,0});total+=a;
            mean=add(mean,mul(b,a));
        }
        if(total>0&&r.anchors.size()>=3){
            mean=mul(mean,1.f/total);
            float xx=0,xy=0,yy=0;
            for(auto& a:r.anchors){
                auto p=r.project(add(sub(c.cloth[a.id].rest,mean),r.anchor));
                a.w/=total;a.u=p[0];a.v=p[1];
                xx+=a.w*a.u*a.u;xy+=a.w*a.u*a.v;yy+=a.w*a.v*a.v;
            }
            auto den=xx*yy-xy*xy;
            if(den>1.e-9f){
                for(auto& a:r.anchors){
                    float du=a.w*(yy*a.u-xy*a.v)/den;
                    a.v=a.w*(xx*a.v-xy*a.u)/den;
                    a.u=du;
                }
            }else r.anchors.clear();
        }else r.anchors.clear();
    }
    // A short clasp sewn into a rigid belt cannot swing like a pendant.
    // Identify it from the rigid ends of triangles crossing the moving
    // skirt boundary. Do not infer a fastening from the label alone.
    template<class C>bool fitClasp(const C& c,const Candidate& q,std::set<size_t>& rim)const{
        bool seated=false;
        for(auto& f:overlayRim)for(auto j:f)if(j>=boundary){
            auto p=c.cloth[j].rest;
            for(auto v:q.rest){
                auto d=sub(p,v);
                if(dot(d,d)<.045f*.045f){rim.insert(j);seated=true;break;}
            }
        }
        return seated;
    }
    std::vector<std::pair<size_t,float>> waistband;
    template<class C>void fitBand(const C& c,const std::set<size_t>& rim){
        if(rim.empty())return;
        for(size_t i=0;i<boundary;++i){
            float gap=1.f;
            for(auto j:rim){
                auto d=sub(c.cloth[i].rest,c.cloth[j].rest);
                gap=std::min(gap,dot(d,d));
            }
            // Follow the first row, taper smoothly into the free skirt.
            float u=std::clamp((std::sqrt(gap)-.03f)/.14f,0.f,1.f);
            if(u<1)waistband.emplace_back(i,1.f-u*u*(3.f-2.f*u));
        }
    }
    // Keep the moving skirt from folding up over its fixed seam. Retain
    // outward clearance and the downward slope of a flared waist, then
    // let the ordinary leg, strain and winding constraints finish.
    template<class C>void supportBand(C& c)const{
        if(waistband.empty())return;
        auto up=unit(C::col(c.skin.at(c.hip),4));
        for(auto [i,w]:waistband){
            auto d=c.offset[i],p=c.posed[i];
            auto radial=unit(sub(p,mul(up,dot(p,up))));
            float lift=dot(d,up);
            float flare=std::max(0.f,dot(sub(d,mul(up,lift)),radial));
            c.offset[i]=sub(d,mul(up,w*std::max(0.f,lift+.6f*flare)));
        }
    }
    template<class C>void prepare(const ExternalRig& rig,const RigPlan& plan,C& c,Pieces& pieces){
        const auto& marks=plan.drapes;
        boundary=c.cloth.size();
        if(rig.profile=="PMX"||marks.ornaments.empty()||c.faces.empty())return;
        std::vector<std::vector<size_t>> remap(c.parts.size());
        buildRim(rig,plan,c,marks,pieces);
        auto candidates=gather(rig,plan,c,pieces);
        std::set<size_t> rim;
        for(auto& [branch,q]:candidates){
            if(q.faces.size()<4)continue;
            const bool layered=marks.overlays.contains(branch);
            float bottom=1.e6f,top=-1.e6f;
            for(auto v:q.rest){bottom=std::min(bottom,v[1]);top=std::max(top,v[1]);}
            if(top-bottom<.04f||bottom>c.center[1]+.115f||top>c.center[1]+.265f||top<c.center[1]-.18f)continue;
            const size_t stride=(q.rest.size()+1023)/1024;
            float low=1.e6f,high=-1.e6f;
            P median{},tip{};int samples=0,outer=0,negative=0,tips=0;
            for(size_t j=0;j<q.rest.size();++j){
                auto v=q.rest[j];if(q.mass[j]<.5f)continue;
                if(v[1]<bottom+.2f*(top-bottom)){tip=add(tip,v);++tips;}
                if(j%stride)continue;
                auto h=bindClearance(v,c,branch,layered);
                if(h>.25f)continue;
                if(h>.002f)++outer;
                if(h<-.01f)++negative;
                low=std::min(low,v[1]);high=std::max(high,v[1]);
                median=add(median,v);++samples;
            }
            // A sculpted accessory may end in its support-weighted backing.
            // Only infer that edge for an already well-covered outer shell.
            if(layered&&!tips&&samples>20&&outer*10>=samples*9&&negative==0)
                for(auto p:q.rest)if(p[1]<bottom+.2f*(top-bottom)){tip=add(tip,p);++tips;}
            if(samples<2||outer*4<3*samples||negative*10>samples||high-low<.004f||!tips)continue;
            P root{};size_t roots=0;
            for(auto v:q.rest)if(v[1]>=top-.012f){root=add(root,v);++roots;}
            root=mul(root,1.f/roots);
            auto dir=sub(mul(median,1.f/samples),c.center);dir[1]=0;
            if(dot(dir,dir)<1.e-8f)continue;
            auto radial=unit(dir);
            auto fall=sub(mul(tip,1.f/tips),root);
            float tilt=std::clamp(dot(fall,radial)/(top-bottom),0.f,1.5f);
            auto down=P{0,-1,0};
            Part r;
            r.overlay=layered;r.anchor=root;r.right=cross(radial,down);
            r.along=unit(add(down,mul(radial,tilt)));
            r.normal=unit(sub(radial,mul(down,tilt)));
            // Fit the strip itself, rather than a radial plane. A sash
            // can start at one hip and cross the entire rear panel.
            P mean{};
            for(auto p:q.rest)mean=add(mean,r.project(p));
            mean=mul(mean,1.f/q.rest.size());
            float aa=0,bb=0,ab=0,az=0,bz=0;
            for(auto p:q.rest){
                auto u=sub(r.project(p),mean);
                aa+=u[0]*u[0];bb+=u[1]*u[1];ab+=u[0]*u[1];az+=u[0]*u[2];bz+=u[1]*u[2];
            }
            float determinant=aa*bb-ab*ab;
            if(!layered&&determinant>1.e-8f){
                auto candidate=unit(sub(r.normal,add(mul(r.right,(az*bb-bz*ab)/determinant),
                                                        mul(r.along,(bz*aa-az*ab)/determinant))));
                if(dot(candidate,r.normal)>.72f&&dot(candidate,radial)>.5f&&candidate[1]>-.12f){
                    r.normal=candidate;
                    r.right=unit(cross(candidate,down));
                    r.along=unit(cross(r.right,candidate));
                }
            }
            r.compact=r.overlay||(top-bottom<.28f&&bottom>c.center[1]-.13f);
            if(r.compact){
                // A long pendant hangs close to vertical. A belt knot sits
                // over the sloping upper rim rather than a vertical wall.
                r.clasp=layered&&top>=c.center[1]&&top-bottom<.18f&&fitClasp(c,q,rim);
                float theta=layered?(top-bottom>.28f?.12f:.85f):.72f;
                if(r.clasp)theta=1.2f;
                r.normal=sub(mul(radial,std::cos(theta)),mul(down,std::sin(theta)));
                r.along=add(mul(down,std::cos(theta)),mul(radial,std::sin(theta)));r.right=cross(radial,down);
            }
            if(layered&&top<c.center[1])fitMount(c,r,q,top,bottom);
            r.support=*std::min_element(q.mass.begin(),q.mass.end())>.05f?.055f:0.f;
            if(!r.compact&&r.support>0){
                // A thick bow needs a longer lever and a wider local
                // palette than a flat strip of the same hanging length.
                float rear=0,front=0;
                for(auto p:q.rest){
                    float z=r.project(p)[2];
                    rear=std::min(rear,z);front=std::max(front,z);
                }
                r.support=std::max(r.support,std::min(.6f*(top-bottom),front-rear));
            }
            r.radius=std::clamp(.9f*(top-bottom),.35f,.53f);
            if(!r.compact&&r.support==0&&q.pins.empty()){
                // A short free bow can rotate above the first weighted
                // row. A vanishing lever there amplifies a grazing touch.
                r.support=std::clamp(.5f*(r.radius-(top-bottom)),0.f,.055f);
            }
            // Estimate the neutral surface in short slices. With a single
            // radius measured from the root, a convex bow would stretch
            // proportionally to its distance from that plane.
            for(int k=0;k<Steps;k++){
                float t=(k+.5f)*r.radius/Steps-r.support;
                float w=0,s=0;
                for(auto p:q.rest){
                    auto v=r.project(p);
                    float a=std::max(0.f,1.f-std::abs(v[1]-t)*Steps/(2*r.radius));
                    s+=v[2]*a;w+=a;
                }
                if(w>0)r.profile[k]=std::clamp(s/w,-.25f*r.radius,.25f*r.radius);
            }
            r.branch=branch;r.drop=top-bottom;
            const size_t start=c.cloth.size();
            for(size_t j=0;j<q.rest.size();++j){
                r.nodes.push_back(c.cloth.size());
                c.cloth.push_back({q.rest[j],q.skin[j]});
            }
            if(!r.overlay)fitWeights(r,q,start);
            if(!r.compact)r.flex.setup(q.rest,q.faces);
            std::vector<bool> connected(q.rest.size());for(auto f:q.faces)for(auto i:f)connected[i]=true;
            for(auto [i,k]:q.pins)if(connected[k]&&(r.pins.empty()||r.pins.back()!=i))r.pins.push_back(i);
            for(auto [p,j,k]:q.links)if(connected[k]){
                if(remap[p].empty()){
                    remap[p].assign(rig.parts[p].vertices.size(),SIZE_MAX);
                    for(size_t t=0;t<c.parts[p].links.size();++t)remap[p][c.parts[p].links[t].first]=t;
                }
                size_t at=remap[p][j];
                if(at==SIZE_MAX)c.parts[p].links.emplace_back(j,start+k);
                else c.parts[p].links[at].second=start+k;
            }
            for(auto f:q.faces){for(auto& i:f)i+=start;r.faces.push_back(f);}
            indexFaces(r,q,c,start);
            ribbons.push_back(std::move(r));
        }
        fitBand(c,rim);
        if(ribbons.empty()){c.cloth.resize(boundary);surfaceEnd=boundary;topFaces.clear();overlayRim.clear();sourceBranch.clear();}
    }
    struct Box {
        P lo,hi;
        void set(P a,P b,P d){
            for(int k=0;k<3;++k){
                lo[k]=std::min(a[k],std::min(b[k],d[k]));
                hi[k]=std::max(a[k],std::max(b[k],d[k]));
            }
        }
        bool overlaps(const Box& b)const{
            return lo[0]<=b.hi[0]&&lo[1]<=b.hi[1]&&hi[0]>=b.lo[0]&&hi[1]>=b.lo[1]&&lo[2]<=b.hi[2];
        }
    };
    struct Surf {Face ids;Box box;bool seam;};
    std::vector<P> projected;
    std::vector<float> lever;
    std::vector<Surf> active;
    std::vector<uint8_t> masks;
    static float det(P a,P b){return a[0]*b[1]-a[1]*b[0];}
    using Contact=std::array<float,4>;
    // Project the overlap polygon, including edge/edge crossings. On a
    // triangle each gap and each lever is affine; their ratio reaches its
    // maximum at one of the clipped vertices.
    float overlap(Face a,Face b,float solved)const{
        auto origin=projected[b[0]];
        auto e=sub(projected[b[1]],origin),f=sub(projected[b[2]],origin);
        float area=det(e,f);
        if(std::abs(area)<1.e-10f)return 0;
        Contact polygon[2][10];
        int count=3;
        for(int i=0;i<3;++i){
            auto h=sub(projected[a[i]],origin);
            float x=det(h,f)/area,y=det(e,h)/area;
            polygon[0][i]={x,y,e[2]*x+f[2]*y-h[2],lever[a[i]]};
        }
        auto& tri=polygon[0];
        if(tri[0][2]<=0&&tri[1][2]<=0&&tri[2][2]<=0)return 0;
        if(solved>0&&tri[0][2]+.00075f<=tri[0][3]*solved&&tri[1][2]+.00075f<=tri[1][3]*solved&&
            tri[2][2]+.00075f<=tri[2][3]*solved)return 0;
        for(int k=0;k<3;++k){
            auto dist=[&](const Contact& p){return k==2?1-p[0]-p[1]:p[k];};
            auto& src=polygon[k%2];auto& dst=polygon[1-k%2];
            auto p=src[count-1];float s=dist(p);
            int n=0;
            for(int i=0;i<count;++i){
                auto q=src[i];float t=dist(q);
                if((s<0)!=(t<0)){
                    float u=s/(s-t);
                    for(int j=0;j<4;++j)dst[n][j]=p[j]+u*(q[j]-p[j]);
                    ++n;
                }
                if(t>=0)dst[n++]=q;
                p=q;s=t;
            }
            if(!n)return 0;
            count=n;
        }
        float result=0;
        for(int k=0;k<count;++k){
            auto& p=polygon[1][k];
            if(p[2]>0&&p[3]>.006f)result=std::max(result,(p[2]+std::min(.00075f,p[2]))/p[3]);
        }
        return result;
    }
    std::vector<P> local,compensate;
    std::vector<Box> coverBoxes,groups;
    Box boxOf(Face a)const{
        Box box;box.set(projected[a[0]],projected[a[1]],projected[a[2]]);return box;
    }
    static void extend(Box& a,const Box& b){
        for(int k=0;k<3;k++){a.lo[k]=std::min(a.lo[k],b.lo[k]);a.hi[k]=std::max(a.hi[k],b.hi[k]);}
    }
    float required(const Part& r){
        coverBoxes.resize(r.faces.size());
        groups.resize(r.tree.size());
        for(size_t j=0;j<r.faces.size();++j)coverBoxes[j]=boxOf(r.faces[j]);
        for(size_t k=r.tree.size();k-->0;){
            auto& t=r.tree[k];auto& box=groups[k];
            if(t.other){box=groups[k+1];extend(box,groups[t.other]);}
            else{
                box=coverBoxes[t.first];
                for(size_t j=t.first+1;j<t.last;++j)extend(box,coverBoxes[j]);
            }
        }
        float need=0;
        for(const auto& b:active){
            for(size_t k=0;k<groups.size();){
                auto& t=r.tree[k];
                // Overlay levers are all one. No deeper triangle can
                // change the answer once its enclosing box is clear.
                if(!groups[k].overlaps(b.box)||(r.overlay&&groups[k].lo[2]+need>b.box.hi[2]+.000751f)){
                    k=t.next;continue;
                }
                if(!t.other)for(size_t j=t.first;j<t.last;++j)
                    if((!b.seam||r.outer[j]>=1)&&coverBoxes[j].overlaps(b.box)&&
                       (!r.overlay||coverBoxes[j].lo[2]+need<=b.box.hi[2]+.000751f))
                        need=std::max(need,overlap(r.faces[j],b.ids,need));
                ++k;
            }
        }
        return need;
    }
    template<class C>P broadPhase(const Part& r,C& c){
        Box range{};range.lo.fill(1.e5f);range.hi.fill(-1.e5f);
        for(auto i:r.nodes){
            projected[i]=r.project(local[i]);
            for(int k=0;k<3;++k){
                range.lo[k]=std::min(range.lo[k],projected[i][k]);
                range.hi[k]=std::max(range.hi[k],projected[i][k]);
            }
            float t=std::max(0.f,projected[i][1])+r.support;
            t=std::min(t,r.radius);
            lever[i]=r.compact?1.f:t*(1.f-.5f*t/r.radius);
            c.offset[i]={};
        }
        // Enclose the sweep, including an anchor which may swing
        // a little towards the body while the tip lifts out.
        P axis{};
        if(r.compact){
            int points=0;
            for(auto i:r.nodes)if(c.cloth[i].rest[1]>=r.anchor[1]-.008f){axis=add(axis,projected[i]);++points;}
            axis=mul(axis,1.f/std::max(points,1));
            for(auto i:r.nodes){
                auto p=projected[i],d=sub(p,axis);
                range.lo[1]=std::min(range.lo[1],p[1]-.5f*std::max(0.f,d[1])-.87f*std::max(0.f,d[2]));
                range.hi[1]=std::max(range.hi[1],p[1]-.5f*std::min(0.f,d[1])-.87f*std::min(0.f,d[2]));
                range.lo[2]=std::min(range.lo[2],p[2]-.5f*std::max(0.f,d[2])+.87f*std::min(0.f,d[1]));
            }
            range.lo[1]-=CompactShift;
        }else{
            // The bend is monotone and ends tangent. The integrated
            // change in neutral depth is bounded by the largest slice
            // depth times the total turn. Include the final sliding step.
            float arc=.25f*r.radius*MaxBend;
            float behind=std::min(0.f,range.lo[1]+r.support);
            range.lo[1]=std::min(range.lo[1],-r.support-arc)-std::max(0.f,range.hi[2])-LongShift;
            range.hi[1]=std::max(range.hi[1],-r.support)+arc-std::min(0.f,range.lo[2]);
            range.lo[2]=std::min(range.lo[2],.36f*range.lo[2])+behind;
        }
        masks.resize(surfaceEnd);
        for(size_t i=0;i<surfaceEnd;++i){
            auto p=r.project(local[i]);
            projected[i]=p;
            masks[i]=uint8_t((p[0]<range.lo[0])|((p[0]>range.hi[0])<<1)|
                ((p[1]<range.lo[1])<<2)|((p[1]>range.hi[1])<<3)|((p[2]<range.lo[2])<<4)|((sourceBranch[i]==r.branch)<<5));
        }
        active.clear();
        for(auto* list:{&c.faces,&topFaces,&overlayRim})if(r.overlay||list!=&overlayRim)for(const auto& f:*list){
            if(masks[f[0]]&masks[f[1]]&masks[f[2]])continue;
            active.push_back({f,boxOf(f),list==&topFaces&&!r.compact});
        }
        return axis;
    }
    float clearance(const Part& r){
        for(auto i:r.nodes)lever[i]=1;
        return required(r);
    }
    void shiftClear(Part& r,float need,float cap){
        // Follow the skirt round the top of the contact when a pure
        // normal correction would separate the anchor from the waist.
        float distance=std::clamp(need-.006f,0.f,cap);
        if(distance>0){
            float slide=0;
            for(float step:{.25f,.5f,.75f,1.f}){
                float test=distance*step*.9f;
                for(auto i:r.nodes)projected[i][1]-=test-slide;
                float value=clearance(r);
                if(value*value+test*test*.72f >= need*need+slide*slide*.72f){
                    for(auto i:r.nodes)projected[i][1]+=test-slide;
                    break;
                }
                slide=test;
                need=value;
            }
        }
        r.shift=std::min(need,cap);
        for(auto i:r.nodes)projected[i][2]+=r.shift;
    }
    // Swing a short bag or clasp as a rigid object about its attachment.
    void hinge(Part& r,P axis){
        auto turn=[&](float a,float out){
            float co=std::cos(a),si=std::sin(a);
            for(auto i:r.nodes){
                auto x=sub(r.project(local[i]),axis);
                projected[i][1]=axis[1]+co*x[1]-si*x[2];
                projected[i][2]=axis[2]+si*x[1]+co*x[2]+out;
            }
        };
        float distance=required(r);
        if(distance<=0)return;
        // Penalise angular travel as well as residual translation.
        // Otherwise a grazing edge can swing an entire buckle to save
        // only a fraction of a millimetre at its point of attachment.
        float square=0;
        for(auto i:r.nodes){
            auto d=sub(projected[i],axis);
            square+=d[1]*d[1]+d[2]*d[2];
        }
        square/=r.nodes.size();
        float best=distance,theta=0,cost=distance*distance;
        float arm=r.drop;
        for(int k=0;k<5;++k){
            float a=std::min(1.04f,theta+std::max(.01f,best/arm));
            turn(a,0);
            float delta=required(r);
            float travel=delta*delta+square*(1-std::cos(a));
            if(delta>=best||(best<=CompactShift&&travel>=cost))break;
            cost=travel;best=delta;theta=a;
            if(best<=.0002f||a>=1.04f)break;
        }
        turn(theta,0);
        r.angle=std::max(theta,.0001f);
        shiftClear(r,best,CompactShift);
    }
    // Integrate a decreasing bend angle along the strip, then continue
    // tangent at the free end. Chords include the depth of the neutral
    // surface so that a flared or curved rest shape can keep its length.
    void bend(Part& r){
        float extra=0;
        for(int pass=0;pass<12;++pass){
            float need=required(r);
            if(need<=0)return;
            if(r.angle>=MaxBend){
                extra=std::min(Spread,extra+std::min(.4f,2.8f*need));
            }else r.angle=std::min(MaxBend,std::max(.002f,r.angle+need*1.03f));
            float si=std::sin(r.angle),co=std::cos(r.angle);
            float hstep=r.radius/Steps;
            std::array<float,Steps+1> dy{},dz{};
            // Additional pressure rolls the middle over the obstacle.
            // Both ends retain their tangents, even at saturation.
            std::array<float,Steps+1> incline{};
            for(int k=0;k<=Steps;++k){
                float t=float(k)/Steps;
                incline[k]=r.angle*(1-t)+extra*t*(1-t);
            }
            for(int k=0;k<Steps;++k){
                float middle=.5f*(incline[k]+incline[k+1]);
                float turn=incline[k]-incline[k+1];
                float chord=(hstep-turn*r.profile[k])*(1.f-turn*turn/24);
                dy[k+1]=dy[k]+chord*std::cos(middle);
                dz[k+1]=dz[k]+chord*std::sin(middle);
            }
            for(auto i:r.nodes){
                auto w=r.project(local[i]);
                float d=w[1]+r.support;
                if(d<=0){
                    projected[i][1]=d*co-w[2]*si-r.support;
                    projected[i][2]=d*si+w[2]*co;
                    continue;
                }
                float distance=std::min(d,r.radius);
                int k=std::min(Steps-1,int(distance/hstep));
                float x=distance-k*hstep,dt=x*(incline[k]-incline[k+1])/hstep;
                float a=incline[k]-dt;
                float chord=(x-dt*r.profile[k])*(1.f-dt*dt/24);
                projected[i][1]=w[1]+(dy[k]+chord*std::cos(a+.5f*dt)-distance)-w[2]*std::sin(a);
                projected[i][2]=dz[k]+chord*std::sin(a+.5f*dt)+w[2]*std::cos(a);
            }
            if(extra>=Spread&&r.angle>=MaxBend)break;
        }
        float remaining=clearance(r);
        if(remaining>0)shiftClear(r,remaining,LongShift);
    }
    template<class C>void followMount(const C& c,Part& r,const auto& h){
        auto bindRight=r.right,bindAlong=r.along,bindNormal=r.normal;
        P shift{},u{},v{};
        for(auto a:r.anchors){
            auto p=c.cloth[a.id].rest;
            auto before=add(c.center,C::inverseVector(h,sub(C::point(c.blend[a.id],p),c.origin)));
            auto move=sub(local[a.id],before);
            shift=add(shift,mul(move,a.w));u=add(u,mul(move,a.u));v=add(v,mul(move,a.v));
        }
        if(shift==P{}&&u==P{}&&v==P{})return;
        auto limit=[](P d){
            return mul(d,1/std::max(1.f,std::sqrt(dot(d,d))/.68f));
        };
        auto tangent=unit(add(r.right,limit(u)));
        auto normal=unit(cross(add(r.along,limit(v)),tangent));
        if(dot(normal,r.normal)>.01f){
            r.right=tangent;r.normal=normal;r.along=unit(cross(r.right,r.normal));
        }
        for(auto i:r.nodes){
            auto d=sub(local[i],r.center);
            auto delta=add(shift,add(mul(sub(r.right,bindRight),dot(d,bindRight)),
                      add(mul(sub(r.normal,bindNormal),dot(d,bindNormal)),mul(sub(r.along,bindAlong),dot(d,bindAlong)))));
            local[i]=add(local[i],delta);compensate[i]=add(compensate[i],delta);
        }
    }
    // Rotate all disconnected layers together about the fastening. A
    // second exact overlap pass accounts for the swept footprint. A
    // continuous angle avoids discrete target changes at grazing contact.
    template<class C>void liftOverlay(Part& r,P axis,const C& c){
        float depth=clearance(r);
        if(depth<=0)return;
        // Keep intentional tucks in the unposed geometry. Ramp in contact
        // over the first few millimetres of local garment deformation.
        float motion=0;
        auto travel=[&](size_t i){
            auto d=sub(local[i],c.cloth[i].rest);motion=std::max(motion,dot(d,d));
        };
        for(auto i:r.nodes)travel(i);
        if(motion<.000064f)for(auto& f:active)for(auto i:f.ids)travel(i);
        if(motion<1.e-12f)return;
        float blend=std::min(1.f,std::sqrt(motion)/.008f);
        blend*=blend*(3.f-2.f*blend);
        // Slide a clasp along the belt. A rotation about its highest
        // corner would turn the entire front face away from the torso.
        if(r.clasp){
            r.shift=blend*std::min(depth,.25f*r.drop);
            for(auto i:r.nodes)projected[i][2]+=r.shift;
            return;
        }
        float arm=r.drop*(r.anchors.empty()?.85f:1.f);
        r.angle=blend*std::min(.95f,std::atan2(depth,arm));
        float co=std::cos(r.angle),si=std::sin(r.angle);
        for(auto i:r.nodes){
            auto p=sub(projected[i],axis);
            projected[i][1]=axis[1]+co*p[1]-si*p[2];
            projected[i][2]=axis[2]+si*p[1]+co*p[2];
        }
        auto remaining=clearance(r);
        if(remaining>0){
            r.shift=blend*std::min(remaining+.00015f,LongShift);
            for(auto i:r.nodes)projected[i][2]+=r.shift;
        }
    }
    template<class C>void solve(C& c){
        if(ribbons.empty())return;
        auto& h=c.skin.at(c.hip);
        projected.resize(c.cloth.size());
        local.resize(c.cloth.size());lever.resize(c.cloth.size());
        auto x=C::col(h,0),y=C::col(h,4),z=C::col(h,8);
        auto u=cross(y,z),invY=cross(z,x),w=cross(x,y);
        float scale=dot(x,u);
        if(!std::isfinite(scale)||std::abs(scale)<1.e-7f)return;
        scale=1/scale;
        for(size_t i=0;i<c.cloth.size();++i){
            auto p=c.cloth[i].rest;
            if(i<boundary)p=add(p,c.offset[i]);
            auto t=sub(C::point(c.blend[i],p),c.origin);
            local[i]=add(c.center,mul({dot(t,u),dot(t,invY),dot(t,w)},scale));
        }
        compensate.resize(local.size());
        for(auto& r:ribbons){
            for(auto i:r.nodes)compensate[i]={};
            for(auto [i,a,b]:r.relaxed){
                P v{};
                for(size_t m=a;m<b;m++){
                    auto [bone,weight]=r.weights[m];
                    v=add(v,mul(C::point(c.skin[bone],c.cloth[i].rest),weight));
                }
                auto alt=add(c.center,C::inverseVector(h,sub(v,c.origin)));
                compensate[i]=sub(alt,local[i]);local[i]=alt;
            }
            bool relaxed=!r.relaxed.empty();
            if(!r.pins.empty()){
                // A sash stitched into another moving panel inherits
                // part of that seam's motion before resolving contact.
                P inherited{};
                for(auto k:r.pins){
                    auto delta=sub(C::point(c.blend[k],c.offset[k]),C::col(c.blend[k],12));
                    inherited=add(inherited,C::inverseVector(h,delta));
                }
                inherited=mul(inherited,.70f/r.pins.size());
                if(dot(inherited,inherited)>1.e-11f){
                    for(auto i:r.nodes){
                        local[i]=add(local[i],inherited);
                        compensate[i]=add(compensate[i],inherited);
                    }
                    relaxed=true;
                }
            }
            auto bindRight=r.right,bindAlong=r.along,bindNormal=r.normal;
            if(!r.anchors.empty()){followMount(c,r,h);relaxed=true;}
            auto axis=broadPhase(r,c);
            r.angle=0;r.peak=0;
            r.shift=0;
            if(r.overlay)liftOverlay(r,axis,c);
            else if(r.compact)hinge(r,axis);
            else{
                bend(r);
                if(r.angle>0&&r.flex.relax(projected,r.nodes.front())){
                    float v=std::min(clearance(r),LongShift);
                    if(v>0){
                        r.shift+=v;
                        for(auto i:r.nodes)projected[i][2]+=v;
                    }
                }
            }
            if(r.angle<=0&&!relaxed&&r.shift==0)continue;
            ++r.changed;
            for(auto i:r.nodes){
                auto shift=sub(projected[i],r.project(local[i]));
                auto delta=add(mul(r.normal,shift[2]),mul(r.along,shift[1]));
                delta=add(delta,compensate[i]);
                auto v=C::inverseVector(c.blend[i],sub(C::point(h,delta),C::col(h,12)));
                c.offset[i]=v;
                r.peak=std::max(r.peak,std::sqrt(dot(v,v)));
            }
            if(!r.anchors.empty()){r.right=bindRight;r.along=bindAlong;r.normal=bindNormal;}
        }
    }
};
}
