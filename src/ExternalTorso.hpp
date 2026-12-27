#pragma once
#include "ExternalCloth.hpp"
#include <map>
#if defined(_M_X64) || defined(__SSE2__)
#include <xmmintrin.h>
#include <cstring>
#endif

namespace GakuActors {
// Refit a bind-space triangle hierarchy with current Unity skin matrices.
// This is a narrow-phase check, independent of the arm capsules.
struct ExternalTorso {
    using C=ExternalCloth;
    using P=C::P;
    using Tri=std::array<size_t,3>;
    static constexpr float patchLimit=.044f;
    struct Box {
        P lo,hi;
        // Both loads stay inside the six floats. The extra lanes are ignored.
#if defined(_M_X64) || defined(__SSE2__)
        __m128 low()const{
            static_assert(sizeof(Box)==6*sizeof(float));
            __m128 v;std::memcpy(&v,this,sizeof(v));return v;
        }
        __m128 high()const{
            __m128 v;std::memcpy(&v,reinterpret_cast<const char*>(this)+2*sizeof(float),sizeof(v));
            return _mm_shuffle_ps(v,v,_MM_SHUFFLE(0,3,2,1));
        }
#endif
        bool overlaps(const Box& b)const{
#if defined(_M_X64) || defined(__SSE2__)
            return !(_mm_movemask_ps(_mm_or_ps(_mm_cmpgt_ps(low(),b.high()),_mm_cmplt_ps(high(),b.low())))&7);
#else
            for(int k=0;k<3;++k)if(lo[k]>b.hi[k]||hi[k]<b.lo[k])return false;
            return true;
#endif
        }
        void include(P p){
            for(int k=0;k<3;++k){lo[k]=std::min(lo[k],p[k]);hi[k]=std::max(hi[k],p[k]);}
        }
    };
    struct Branch {Box box;size_t begin,end,left{},right{},past{};};
    std::vector<Branch> tree;
    std::vector<Box> shellBounds;
    // First intersection per lock. A moved endpoint invalidates its incident
    // locks. Unchanged hits still receive this pass's projection rule.
    std::vector<size_t> revisit;
    std::vector<C::Node> samples;
    std::vector<Tri> shell,locks;
    std::vector<std::vector<size_t>> adjacent;
    std::vector<P> points,moved,shift,best,base;
    bool splitPatches{};
    float maxTipY{};
    size_t rawHits{},remainingHits{},contacts{};
    static Box bounds(const std::vector<P>& p,const Tri& t){
        Box b{p[t[0]],p[t[0]]};b.include(p[t[1]]);b.include(p[t[2]]);return b;
    }
    void refit(size_t n){
        if(n==0)tested.clear();
        auto& b=tree[n];
        if(b.left){
            b.box=tree[b.left].box;auto& r=tree[b.right].box;
            b.box.include(r.lo);b.box.include(r.hi);
        }else{
            if(shellBounds.empty()){
                // The initial build still partitions shell in place.
                b.box=bounds(points,shell[b.begin]);
                for(size_t i=b.begin+1;i<b.end;i++)for(auto k:shell[i])b.box.include(points[k]);
            }else{
                b.box=shellBounds[b.begin]=bounds(points,shell[b.begin]);
                for(size_t i=b.begin+1;i<b.end;i++){
                    auto& box=shellBounds[i];box=bounds(points,shell[i]);
                    b.box.include(box.lo);b.box.include(box.hi);
                }
            }
        }
    }
    size_t build(size_t begin,size_t end){
        size_t n=tree.size();tree.push_back({{},begin,end});refit(n);
        if(end-begin>6){
            auto d=C::sub(tree[n].box.hi,tree[n].box.lo);
            auto axis=std::max_element(d.begin(),d.end())-d.begin();
            auto mid=(begin+end)/2;
            auto value=[&](const Tri& t){return points[t[0]][axis]+points[t[1]][axis]+points[t[2]][axis];};
            std::nth_element(shell.begin()+begin,shell.begin()+mid,shell.begin()+end,
                [&](const Tri& a,const Tri& b){return value(a)<value(b);});
            auto left=build(begin,mid),right=build(mid,end);
            tree[n].left=left;tree[n].right=right;
        }
        tree[n].past=tree.size();
        return n;
    }
    // With roll enabled, include only sleeve triangles that require
    // same-limb twist or elbow helper weights to meet the ownership test.
    void prepare(const ExternalRig& rig,const RigPlan& plan,C& s,float shoulder,float scale,bool sleeves=false,bool roll=false){
        splitPatches=sleeves;
        maxTipY=shoulder-.10f*scale;
        if(locks.empty())return;
        for(size_t m=0;m<rig.parts.size();m++){
            auto& p=rig.parts[m];
            if(p.attachment!=ExternalPart::Attachment::None||p.pmxSurface!=ExternalPart::PmxSurface::Body||
               !s.parts[m].links.empty()||p.skin.size()!=p.vertices.size())continue;
            using Key=std::tuple<P,std::array<int,4>,std::array<float,4>>;
            std::map<Key,size_t> seen;
            for(size_t j=0;j+2<p.triangles.size();j+=3){
                float core=0,helper=0;bool valid=true;
                for(size_t k=j;k<j+3;++k){
                    auto i=p.triangles[k];auto x=p.vertices.at(i);
                    if(!sleeves&&(std::abs(x[0])>.16f*scale||std::abs(x[2])>.14f*scale||
                       x[1]>shoulder+.025f*scale||x[1]<shoulder-.33f*scale)){valid=false;break;}
                    const auto& w=p.contactWeights(i);
                    for(int q=0;q<4;q++)if(w.weight[q]>0){
                        auto& bone=plan.targets.at(w.index[q]);
                        if(roll&&(bone=="LeftArm_Roll_H"||bone=="RightArm_Roll_H"||
                                  bone=="LeftForeArm_Roll_H"||bone=="RightForeArm_Roll_H"||
                                  bone=="LeftForeArm_H"||bone=="RightForeArm_H"))helper+=w.weight[q];
                        if(sleeves?(bone.ends_with("Arm")||bone.ends_with("Hand")):
                                   (bone.starts_with("Spine")||bone=="Hips"))core+=w.weight[q];
                    }
                }
                if(!valid||core+helper<2.25f||(roll&&core>=2.25f))continue;
                Tri t{};
                for(int k=0;k<3;k++){
                    auto id=p.triangles[j+k];auto x=p.vertices[id];auto& w=p.skin[id];
                    auto [it,fresh]=seen.emplace(Key{x,std::to_array(w.index),std::to_array(w.weight)},points.size());
                    if(fresh){
                        samples.push_back({x,w});points.push_back(x);
                        for(int q=0;q<4;q++)if(w.weight[q]>0)s.used.insert(w.index[q]);
                    }
                    t[k]=it->second;
                }
                shell.push_back(t);
            }
        }
        if(!shell.empty()){
            build(0,shell.size());
            shellBounds.resize(shell.size());
            for(size_t i=0;i<shell.size();++i)shellBounds[i]=bounds(points,shell[i]);
        }
        adjacent.resize(s.cloth.size());
        for(size_t i=0;i<locks.size();++i)for(auto v:locks[i])adjacent[v].push_back(i);
        moved.resize(s.cloth.size());shift.resize(moved.size());
    }
    static bool pierces(const std::vector<P>& p,const Tri& a,const std::vector<P>& q,const Tri& b){
        auto o=q[b[0]],u=C::sub(q[b[1]],o),v=C::sub(q[b[2]],o),n=C::cross(u,v);
        P x=C::sub(p[a[0]],o),y=C::sub(p[a[1]],o),z=C::sub(p[a[2]],o);
        float l=C::dot(x,n),r=C::dot(y,n),s=C::dot(z,n);
        auto edge=[&](P a,P b,float d,float e){
            if(d*e>=0)return false;
            auto w=C::mul(C::cross(C::sub(b,a),a),1/(e-d));
            float f=C::dot(w,v),g=-C::dot(w,u);
            return f>0&&g>0&&f+g<1;
        };
        return edge(x,y,l,r)||edge(y,z,r,s)||edge(z,x,s,l);
    }
    // Nodes are built in preorder. Skip disjoint subtrees without recursion,
    // retaining the exact first-hit order for normals and depth comparisons.
    size_t firstHit(size_t n,const Tri& t,const Box& b)const{
        const auto end=tree[n].past;
        while(n<end){
            auto& node=tree[n];
            if(!node.box.overlaps(b)){n=node.past;continue;}
            ++n;
            if(node.left)continue;
            for(size_t i=node.begin;i<node.end;++i){
                auto& f=shell[i];
                if(shellBounds.empty()?!b.overlaps(bounds(points,f)):!b.overlaps(shellBounds[i]))continue;
                if(pierces(moved,t,points,f)||pierces(points,f,moved,t))return i;
            }
        }
        return SIZE_MAX;
    }
    bool hit(size_t n,const Tri& t,const Box& b,int pass,float scale,float* span=nullptr,size_t* face=nullptr){
        size_t i=firstHit(n,t,b);
        if(i==SIZE_MAX)return false;
        return applyHit(i,t,pass,scale,span,face);
    }
    bool applyHit(size_t i,const Tri& t,int pass,float scale,float* span=nullptr,size_t* face=nullptr){
        auto& f=shell[i];
        if(pass==14){
            if(face)*face=i;
            if(span){
                auto p=points[f[0]];
                auto normal=C::unit(C::cross(C::sub(points[f[1]],p),C::sub(points[f[2]],p)));
                float lo=0,hi=0;
                for(auto v:t){
                    float d=C::dot(normal,C::sub(moved[v],p));
                    lo=std::min(lo,d);hi=std::max(hi,d);
                }
                *span=std::min(-lo,hi);
            }
            return true;
        }
        // At a tight crease, separate the cloth from the lock plane
        // instead of repeatedly following conflicting body normals.
        if(pass>=6){
            auto a=moved[t[0]];
            auto axis=C::unit(C::cross(C::sub(moved[t[1]],a),C::sub(moved[t[2]],a)));
            float lo=0,hi=0;
            for(auto j:f){
                float d=C::dot(axis,C::sub(points[j],a));
                lo=std::min(lo,d);hi=std::max(hi,d);
            }
            auto step=C::mul(axis,std::clamp(hi<-lo?hi+.001f*scale:lo-.001f*scale,-.005f*scale,.005f*scale));
            for(auto j:t)if(C::dot(step,step)>C::dot(shift[j],shift[j]))shift[j]=step;
            return true;
        }
        auto p=points[f[0]];
        auto dir=C::unit(C::cross(C::sub(points[f[1]],p),C::sub(points[f[2]],p)));
        auto rest=samples[f[0]].rest;
        P radial{rest[0],0,rest[2]};
        auto ref=C::cross(C::sub(samples[f[1]].rest,rest),C::sub(samples[f[2]].rest,rest));
        if(C::dot(ref,radial)<0)dir=C::mul(dir,-1);
        for(auto j:t){
            float h=C::dot(C::sub(moved[j],p),dir);
            if(h>=.001f*scale)continue;
            auto step=C::mul(dir,std::min(.008f*scale,.001f*scale-h));
            if(C::dot(step,step)>C::dot(shift[j],shift[j]))shift[j]=step;
        }
        return true;
    }
    // A sleeve correction may require several complete checks against the
    // same torso. Reuse only unchanged triangles from the last full check.
    // refit(0) discards this snapshot even if the hair itself has not moved.
    std::vector<P> tested;
    std::vector<unsigned char> hits;
    std::vector<unsigned char> changed;
    size_t scan(){
        const bool reuse=tested.size()==moved.size()&&hits.size()==locks.size();
        if(reuse){
            changed.resize(moved.size());
            for(size_t i=0;i<moved.size();++i)changed[i]=moved[i]!=tested[i];
        }else hits.resize(locks.size());
        size_t total=0;
        for(size_t i=0;i<locks.size();++i){
            const auto& t=locks[i];
            if(!reuse||changed[t[0]]||changed[t[1]]||changed[t[2]])
                hits[i]=firstHit(0,t,bounds(moved,t))!=SIZE_MAX;
            total+=hits[i];
        }
        tested=moved;
        return total;
    }
    size_t crossings(const C& s,float /*scale*/){
        if(tree.empty())return 0;
        for(size_t i=0;i<moved.size();++i)moved[i]=C::point(s.blend[i],C::add(s.cloth[i].rest,s.offset[i]));
        return scan();
    }
    template<class Project>
    void solve(C& s,float scale,Project project){
        if(tree.empty())return;
        for(size_t i=0;i<samples.size();++i)points[i]=C::point(s.matrix(samples[i].w),samples[i].rest);
        for(size_t i=tree.size();i-->0;)refit(i);
        for(size_t i=0;i<moved.size();++i)moved[i]=C::point(s.blend[i],C::add(s.cloth[i].rest,s.offset[i]));
        size_t least=SIZE_MAX;
        // The shell is fixed during these passes. Only previous hits and
        // faces incident to projected vertices can intersect on the next pass.
        // Keep the original traversal order, including ties between shifts.
        constexpr size_t unknown=SIZE_MAX-1;
        revisit.assign(locks.size(),unknown);
        for(int pass=0;pass<=14;pass++){
            std::fill(shift.begin(),shift.end(),P{});
            size_t count=0;
            for(size_t i=0;i<locks.size();++i){
                auto& t=locks[i];
                auto& face=revisit[i];
                if(face==unknown)face=firstHit(0,t,bounds(moved,t));
                if(face==SIZE_MAX)continue;
                applyHit(face,t,pass,scale);
                ++count;
            }
            if(!pass){rawHits+=count;if(count&&!splitPatches)base=s.offset;}
            if(!count){
                tested=moved;hits.assign(locks.size(),0);
                if(!pass)return;
                least=0;best=s.offset;break;
            }
            if(count<least){least=count;best=s.offset;}
            if(pass==14)break;
            for(size_t i=0;i<moved.size();++i)if(C::dot(shift[i],shift[i])>0){
                auto p=moved[i];
                moved[i]=project(i,shift[i]);++contacts;
                if(moved[i]!=p)for(auto f:adjacent[i])revisit[f]=unknown;
            }
        }
        s.offset=best;
        // A lock can catch on a sharp seam. Try a small common translation,
        // accepting it only when all incident triangles are clear.
        for(size_t i=0;i<moved.size();++i)moved[i]=C::point(s.blend[i],C::add(s.cloth[i].rest,s.offset[i]));
        // A whole lock can cross a sleeve or collar. Translate the local
        // patch coherently, fading to zero over its neighbours. Count every
        // affected face, including the transition to the stationary strand.
        if(least>0){
            std::vector<unsigned char> ring(moved.size(),4);
            std::vector<size_t> patch,affected;
            scan();
            for(size_t j=0;j<locks.size();++j)if(hits[j])
                for(auto i:locks[j])if(ring[i]){ring[i]=0;patch.push_back(i);}
            for(size_t j=0;j<patch.size();++j){
                auto i=patch[j];
                if(ring[i]>=3)continue;
                for(auto f:adjacent[i])for(auto v:locks[f])if(ring[v]==4){
                    ring[v]=ring[i]+1;patch.push_back(v);
                }
            }
            // Opposite locks can be trapped on different sides of the body.
            // Solve disconnected patches independently. Include boundary
            // triangles so an accepted displacement cannot introduce hidden hits.
            std::vector<unsigned char> seen(moved.size());
            std::vector<unsigned char> touched(locks.size());
            std::vector<size_t> group;
            // project(i) reads and updates only vertex i. Stop projecting
            // a rejected translation as soon as it cannot improve the score.
            // Commit every vertex, including any not visited, on acceptance.
            std::vector<size_t> stamp(moved.size());
            size_t trial=0;
            for(auto seed:patch){
                if(seen[seed])continue;
                seen[seed]=1;group.clear();group.push_back(seed);affected.clear();
                // A clear bind over one torso should still release as a
                // single sheet. Only independently moving sleeves and
                // pre-existing coat intersections need separate searches.
                if(!splitPatches){
                    group=patch;
                    for(auto i:group)seen[i]=1;
                }
                size_t local=0;
                for(size_t j=0;j<group.size();++j){
                    auto i=group[j];
                    for(auto f:adjacent[i]){
                        if(touched[f])continue;
                        touched[f]=1;affected.push_back(f);
                        auto& t=locks[f];
                        local+=hit(0,t,bounds(moved,t),14,scale);
                        for(auto v:t)if(!seen[v]&&ring[v]<4){seen[v]=1;group.push_back(v);}
                    }
                }
                if(!local)continue;
                least-=local;
                for(float d:{.010f,.020f,.032f,patchLimit}){
                    int side=d<.03f?3:5;
                    for(int j=0;j<side*side*side&&local;j++){
                        int x=j%side-side/2,y=j/side%side-side/2,z=j/side/side-side/2;
                        if(std::max({std::abs(x),std::abs(y),std::abs(z)})!=side/2)continue;
                        auto axis=C::unit({float(x),float(y),float(z)});
                        ++trial;
                        P steps[4];
                        for(int r=0;r<4;++r)steps[r]=C::mul(axis,d*scale*(1-.25f*r));
                        auto visit=[&](size_t i){
                            if(ring[i]>=4||stamp[i]==trial)return;
                            stamp[i]=trial;
                            s.offset[i]=splitPatches?best[i]:base[i];
                            moved[i]=project(i,steps[ring[i]]);
                        };
                        size_t count=0;
                        for(size_t k=0;k<affected.size();++k){
                            auto& t=locks[affected[k]];
                            for(auto i:t)visit(i);
                            if(!hit(0,t,bounds(moved,t),14,scale))continue;
                            std::swap(affected[k],affected[count++]);
                            if(count>=local)break;
                        }
                        if(count<local){
                            local=count;
                            for(auto i:group){visit(i);best[i]=s.offset[i];}
                        }
                    }
                }
                least+=local;
                for(auto i:group){
                    s.offset[i]=best[i];
                    moved[i]=C::point(s.blend[i],C::add(s.cloth[i].rest,s.offset[i]));
                }
            }
        }
        size_t budget=least?8:0;
        for(auto& t:locks){
            if(!budget)break;
            if(!hit(0,t,bounds(moved,t),14,scale))continue;
            --budget;
            // When several crossed triangles share a single tip, release
            // that tip without disturbing the other two corners.
            for(auto id:t){
                if(adjacent[id].size()<2)continue;
                auto saved=moved[id];
                for(int j=0;j<27;++j){
                    if(j==13)continue;
                    auto axis=C::unit({float(j%3-1),float(j/3%3-1),float(j/9-1)});
                    moved[id]=project(id,C::mul(axis,.008f*scale));
                    bool clear=true;
                    for(auto f:adjacent[id]){
                        auto& tri=locks[f];
                        if(hit(0,tri,bounds(moved,tri),14,scale)){clear=false;break;}
                    }
                    if(clear){best[id]=s.offset[id];break;}
                    moved[id]=saved;s.offset[id]=best[id];
                }
                if(moved[id]!=saved)break;
            }
            if(!hit(0,t,bounds(moved,t),14,scale))continue;
            std::array<P,3> original{moved[t[0]],moved[t[1]],moved[t[2]]};
            bool solved=false;
            for(float step:{.0015f,.003f,.006f,.010f,.014f}){
                for(int j=0;j<27&&!solved;j++){
                    if(j==13)continue;
                    P delta=C::mul(C::unit({float(j%3-1),float(j/3%3-1),float(j/9-1)}),step*scale);
                    for(int k=0;k<3;k++)moved[t[k]]=project(t[k],delta);
                    solved=true;
                    for(auto id:t){
                        for(auto f:adjacent[id]){
                            auto& tri=locks[f];
                            if(hit(0,tri,bounds(moved,tri),14,scale)){solved=false;break;}
                        }
                        if(!solved)break;
                    }
                    if(!solved)for(int k=0;k<3;k++){
                        moved[t[k]]=original[k];s.offset[t[k]]=best[t[k]];
                    }
                }
                if(solved){for(auto id:t)best[id]=s.offset[id];break;}
            }
        }
        // A saturated tip can pin an entire fan of faces against a coat.
        // A single corner or triangle cannot move clear without its neighbours.
        // Retry only one compact, fully crossed fan away from the shoulders.
        if(!splitPatches&&least>=3){
            std::vector<size_t> stuck;
            for(size_t i=0;i<locks.size()&&stuck.size()<=8;++i){
                auto& t=locks[i];
                if(hit(0,t,bounds(moved,t),14,scale))stuck.push_back(i);
            }
            if(stuck.size()>=3&&stuck.size()<=8)for(auto tip:locks[stuck.front()]){
                if(adjacent[tip]!=stuck||C::dot(s.offset[tip],s.offset[tip])<.99f*patchLimit*patchLimit*scale*scale)continue;
                std::vector<size_t> fan{tip};
                for(auto f:stuck)for(auto id:locks[f])
                    if(std::find(fan.begin(),fan.end(),id)==fan.end())fan.push_back(id);
                if(fan.size()!=stuck.size()+1)continue;
                if(std::any_of(fan.begin(),fan.end(),[&](size_t id){
                    auto v=C::sub(s.cloth[id].rest,s.cloth[tip].rest);
                    return s.cloth[id].rest[1]>maxTipY||C::dot(v,v)>.0004f*scale*scale;
                }))continue;
                for(int j=0;j<125;++j){
                    int x=j%5-2,y=j/5%5-2,z=j/25-2;
                    if(std::max({std::abs(x),std::abs(y),std::abs(z)})!=2)continue;
                    auto delta=C::mul(C::unit({float(x),float(y),float(z)}),.95f*patchLimit*scale);
                    for(auto id:fan)moved[id]=project(id,delta);
                    bool clear=true;
                    for(auto id:fan){
                        for(auto f:adjacent[id]){
                            auto& tri=locks[f];
                            if(hit(0,tri,bounds(moved,tri),14,scale)){clear=false;break;}
                        }
                        if(!clear)break;
                    }
                    if(clear)break;
                    for(auto id:fan){
                        s.offset[id]=best[id];
                        moved[id]=C::point(s.blend[id],C::add(s.cloth[id].rest,s.offset[id]));
                    }
                }
                break;
            }
        }
        // Limit added strain without reintroducing surface contacts.
        for(int pass=0;pass<3;++pass)for(auto [a,b]:s.edges){
            if(s.offset[a]==s.offset[b])continue;
            auto v=C::sub(moved[b],moved[a]);
            auto u=C::sub(s.posed[b],s.posed[a]);
            float len=std::sqrt(C::dot(v,v));
            float limit=1.11f*std::sqrt(C::dot(u,u))+.0006f*scale;
            if(len<=limit)continue;
            if(C::dot(s.offset[a],s.offset[a])>C::dot(s.offset[b],s.offset[b]))std::swap(a,b);
            for(auto i:{a,b}){
                auto delta=C::sub(moved[i==a?b:a],moved[i]);
                float size=std::sqrt(C::dot(delta,delta));
                if(size<=limit)break;
                auto old=moved[i],saved=s.offset[i];
                moved[i]=project(i,C::mul(delta,(size-limit)/size));
                for(auto f:adjacent[i]){
                    auto& t=locks[f];
                    if(hit(0,t,bounds(moved,t),14,scale)){
                        moved[i]=old;s.offset[i]=saved;break;
                    }
                }
            }
        }
        remainingHits+=scan();
    }
};
}
