#pragma once
#include <cstdio>
#include <chrono>
#include "ExternalCloth.hpp"
#include "ExternalTorso.hpp"
#include "ExternalContactRelax.hpp"
#include <memory>
#include <optional>
#include <map>

namespace GakuActors {
// Correct only deep intersections after native Swing. The carrier, bind pose
// and authoring mesh remain untouched. Optional history seeds only the contact pass.
struct ExternalStrands : ExternalCloth {
    uint64_t sleeveSearchNs{},surfaceRepairNs{};
    ExternalTorso torso,sleeves,rollShell;
    ExternalTorso trimGuard;
    struct Arm {int a,b;P start,end;float radius;};
    std::vector<Arm> arms,rollAxes;
    std::vector<P> correction,sums;
    std::vector<float> initialDepth;
    std::vector<unsigned> degree;
    std::vector<float> rearClearance;
    struct SwingShare {int hair,spine;float weight;};
    std::vector<SwingShare> transfer;
    int yawHead=-1,yawSpine=-1;
    int yawLower=-1,yawMiddle=-1;
    P yawPivot{};
    std::vector<float> yawMass;
    std::vector<P> yawLever;
    float shoulder{},scale{};
    size_t rawDeep{},remainingDeep{},tested{},improved{};
    static P closest(P p,P a,P b){
        auto v=sub(b,a);
        float t=std::clamp(dot(sub(p,a),v)/std::max(1.e-9f,dot(v,v)),0.f,1.f);
        return add(a,mul(v,t));
    }
    static bool strand(const ExternalPart& p){
        auto label=p.meshName;
        for(auto& c:label)c=char(std::tolower(static_cast<unsigned char>(c)));
        return p.attachment==ExternalPart::Attachment::None&&
            (p.pmxSurface==ExternalPart::PmxSurface::Hair||label.find("hair")!=std::string::npos||label=="inback");
    }
    void prepare(const ExternalRig& rig,const RigPlan& plan){
        sourceContact=rig.profile=="PMX"&&plan.pmxSource;
        if(rig.fixedHair)return;
        auto find=[&](std::string key){
            auto it=std::find(plan.targets.begin(),plan.targets.end(),key);
            return it==plan.targets.end()?-1:int(it-plan.targets.begin());
        };
        auto pivot=[&](int i){auto& b=plan.bones.at(i).bind;return inverseVector(b,mul(col(b,12),-1));};
        int l=find("LeftArm"),r=find("RightArm");
        if(l<0||r<0)return;
        auto a=pivot(l),b=pivot(r);
        shoulder=(a[1]+b[1])*.5f;scale=std::abs(a[0]-b[0])/.224f;
        if(!(scale>.6f&&scale<1.5f))return;
        for(std::string side:{"Left","Right"}){
            int joints[]={find(side+"Arm"),find(side+"ForeArm"),find(side+"Hand")};
            for(int n=0;n<2;++n){
                int u=joints[n],v=joints[n+1];
                if(u<0||v<0)continue;
                auto start=pivot(u),end=pivot(v),axis=sub(end,start);
                float length=dot(axis,axis);
                if(length<.01f)continue;
                rollAxes.push_back({u,v,start,end,0});
                std::vector<float> samples;
                for(auto& p:rig.parts)if(!strand(p)&&p.skin.size()==p.vertices.size()){
                    for(size_t i=0;i<p.vertices.size();++i){
                        const auto& w=p.contactWeights(i);float arm=0;
                        for(int k=0;k<4;++k)if(w.index[k]==u||w.index[k]==v)arm+=w.weight[k];
                        if(arm<.65f)continue;
                        auto x=sub(p.vertices[i],start);float t=dot(x,axis)/length;
                        if(t<.15f||t>.85f)continue;
                        auto radial=sub(x,mul(axis,t));
                        float dist=std::sqrt(dot(radial,radial));
                        if(dist>.009f*scale&&dist<.065f*scale)samples.push_back(dist);
                    }
                }
                if(samples.size()<12)continue;
                auto q=samples.begin()+samples.size()/4;
                std::nth_element(samples.begin(),q,samples.end());
                arms.push_back({u,v,start,end,std::min(*q,(n?.022f:.030f)*scale)});
            }
        }
        if(arms.empty()&&rollAxes.empty())return;
        int spine=find("Spine2"),head=find("Head"),lower=find("Spine"),middle=find("Spine1");
        auto borrowedShare=[&](const RigWeight& w,float authored){
            // Only recover head mass that actually moved onto the torso.
            // Neck and pre-existing chest anchors keep their own motion.
            float support=0,remaining=0;
            for(int k=0;k<4;k++)if(w.weight[k]>0){
                int id=w.index[k];
                const auto& name=plan.targets.at(id);
                if(id==spine||id==middle||id==lower)support+=w.weight[k];
                else if(id==head||name.find("Hair")!=name.npos||name.find("Ear")!=name.npos)
                    remaining+=w.weight[k];
            }
            return std::clamp(authored-remaining,0.f,support);
        };
        parts.resize(rig.parts.size());
        std::set<std::pair<size_t,size_t>> links;
        for(size_t m=0;m<rig.parts.size();++m){
            auto& src=rig.parts[m];auto& panel=parts[m];
            if(!strand(src)||src.vertices.size()!=src.skin.size())continue;
            // A cropped lock can still use a thorax support joint above
            // shoulder height. Leave fully head-driven short hair untouched.
            bool supported=false;
            if(rig.profile=="PMX"&&src.pmxHead.size()==src.skin.size()&&spine>=0&&head>=0)
                for(size_t j=0;j<src.skin.size()&&!supported;++j)
                    supported=borrowedShare(src.skin[j],src.pmxHead[j].mass)>.001f;
            if(!supported&&
               std::none_of(src.vertices.begin(),src.vertices.end(),[&](auto p){return p[1]<shoulder-.018f*scale;}))continue;
            std::map<P,size_t> unique;
            panel.count=src.vertices.size();
            std::vector<size_t> ids(panel.count,SIZE_MAX);
            for(size_t i=0;i<panel.count;++i){
                auto p=src.vertices[i];
                // Raised arms cross long locks above the neck too. Keep
                // their topology continuous up to the crown.
                if(p[1]>shoulder+.300f*scale)continue;
                auto [it,added]=unique.emplace(p,cloth.size());
                if(added){
                    auto w=src.skin[i];
                    cloth.push_back({p,w});
                    for(int k=0;k<4;++k)if(w.weight[k]>0)used.insert(w.index[k]);
                }
                ids[i]=it->second;panel.links.emplace_back(i,it->second);
            }
            for(size_t j=0;j+2<src.triangles.size();j+=3)for(int k=0;k<3;++k){
                auto x=ids.at(src.triangles[j+k]),y=ids.at(src.triangles[j+(k+1)%3]);
                if(k==0){
                    auto z=ids.at(src.triangles[j+2]);
                    if(x!=SIZE_MAX&&y!=SIZE_MAX&&z!=SIZE_MAX)torso.locks.push_back({x,y,z});
                }
                if(x!=SIZE_MAX&&y!=SIZE_MAX&&x!=y)links.emplace(std::min(x,y),std::max(x,y));
            }
        }
        if(cloth.empty())return;
        torso.prepare(rig,plan,*this,shoulder,scale);
        sleeves.locks=torso.locks;
        sleeves.prepare(rig,plan,*this,shoulder,scale,true);
        // Keep the original capsule radii and centreline solve unchanged.
        // Only the disjoint set of helper-weighted faces needs a second BVH.
        rollShell.locks=torso.locks;
        rollShell.prepare(rig,plan,*this,shoulder,scale,true,true);
        if(arms.empty()&&rollShell.tree.empty()){used.clear();return;}
        if(!rollShell.tree.empty())for(auto& arm:rollAxes){used.insert(arm.a);used.insert(arm.b);}
        for(auto& arm:arms){used.insert(arm.a);used.insert(arm.b);}
        // Reuse only native Swing transforms already bound by this import.
        // A short carrier can have no corresponding rear chain.
        if(rig.profile=="PMX"&&spine>=0&&head>=0&&!torso.tree.empty()){
            yawMass.assign(cloth.size(),1.f);
            yawLever.resize(cloth.size());
            yawPivot=pivot(head);
            // Rotate the source lever about the fitted head, keeping any
            // carrier translation and Swing relative to that point.
            auto headBone=std::find(rig.bones.begin(),rig.bones.end(),"Head");
            auto shoulderBone=std::find(rig.bones.begin(),rig.bones.end(),"LeftArm");
            if(!sourceContact&&headBone!=rig.bones.end()&&shoulderBone!=rig.bones.end()){
                auto h=rig.origins.at(headBone-rig.bones.begin());
                auto a=rig.origins.at(shoulderBone-rig.bones.begin());
                auto b=pivot(l);
                yawPivot={h[0]*rig.x,b[1]+h[1]-a[1],b[2]+(h[2]-a[2])*rig.z};
            }
            for(size_t m=0;m<parts.size();++m){
                auto& src=rig.parts[m];
                for(auto [j,i]:parts[m].links){
                    if(src.pmxHead.size()!=parts[m].count){yawMass[i]=0;continue;}
                    auto h=src.pmxHead[j];
                    float borrowed=borrowedShare(cloth[i].w,h.mass);
                    if(borrowed<=yawMass[i]){
                        yawMass[i]=borrowed;
                        // Recover the rest-space lever only on supported locks.
                        // Swing still supplies the live rotation and inertia.
                        P original{h.x*rig.x,0,h.z*rig.z};
                        yawLever[i]=sub(mul(original,h.mass),mul(sub(cloth[i].rest,yawPivot),h.mass-borrowed));
                    }
                }
            }
            if(*std::max_element(yawMass.begin(),yawMass.end())>.001f){
                yawHead=head;yawSpine=spine;yawLower=lower;yawMiddle=middle;
                used.insert(head);used.insert(spine);
            }else {yawMass.clear();yawLever.clear();}
        }
        if(spine>=0&&head>=0&&(!rollShell.tree.empty()||!sleeves.tree.empty())){
            std::vector<std::pair<int,P>> rear;
            auto crown=pivot(head);
            for(int k:used){
                auto& name=plan.targets[k];
                if(!name.ends_with("_S")||name.find("Hair")==std::string::npos)continue;
                auto p=pivot(k);
                if(p[2]<crown[2]-.008f*scale)rear.emplace_back(k,p);
            }
            if(!rear.empty())transfer.reserve(cloth.size());
            if(!rear.empty())for(const auto& node:cloth){
                auto p=node.rest;
                float weight=0;
                for(int j=0;j<4;++j)if(node.w.index[j]==spine)weight+=node.w.weight[j];
                weight*=std::clamp((shoulder+.055f*scale-p[1])/(.095f*scale),0.f,1.f);
                int bone=-1;float best=1.e6f;
                if(weight>0&&p[2]<crown[2])for(auto [k,q]:rear){
                    if(p[0]*q[0]<-.0002f*scale*scale)continue;
                    auto delta=sub(q,p);delta[1]*=.55f;
                    float dist=dot(delta,delta);
                    if(dist<best){best=dist;bone=k;}
                }
                transfer.push_back({bone,spine,weight});
            }
        }
        followContactPose=rig.profile!="PMX";
        if(followContactPose&&spine>=0&&used.count(spine)&&!torso.tree.empty()){
            shoulderGuide=spine;
            for(size_t i=0;i<cloth.size();++i){
                auto v=cloth[i].rest;
                if(v[2]>-.002f*scale&&v[1]>shoulder-.12f*scale&&v[1]<shoulder+.13f*scale)
                    shoulderLocks.push_back(i);
            }
            if(!shoulderLocks.empty())for(size_t i=0;i<torso.samples.size();i++){
                auto v=torso.samples[i].rest;
                if(v[2]>-.015f*scale&&v[1]>shoulder-.15f*scale)shoulderPoints.push_back(i);
            }
        }
        edges.assign(links.begin(),links.end());
        degree.resize(cloth.size());
        for(auto [x,y]:edges){++degree[x];++degree[y];}
        // Test only back-facing locks that already intersect the fitted
        // torso in bind pose. Spread the correction over their neighbours.
        if(!torso.tree.empty()){
            rearClearance.assign(cloth.size(),0);
            for(size_t i=0;i<cloth.size();++i)torso.moved[i]=cloth[i].rest;
            for(auto& t:torso.locks){
                if(!torso.hit(0,t,torso.bounds(torso.moved,t),14,scale))continue;
                for(auto i:t){
                    auto v=cloth[i].rest;
                    if(rearClearance[i]>0||v[2]>-.05f*scale||v[1]>shoulder-.055f*scale)continue;
                    float depth=0;
                    for(auto q:torso.points){
                        float x=v[0]-q[0],y=v[1]-q[1];
                        depth=std::max(depth,v[2]-q[2]-.5f*std::sqrt(x*x+y*y));
                    }
                    torso.splitPatches=true;
                    rearClearance[i]=std::min(.046f*scale,depth+.012f*scale);
                }
            }
            for(int pass=0;pass<4;++pass)for(auto [a,b]:edges){
                auto v=sub(cloth[a].rest,cloth[b].rest);
                float d=.18f*std::sqrt(dot(v,v))+.001f*scale;
                rearClearance[a]=std::max(rearClearance[a],rearClearance[b]-d);
                rearClearance[b]=std::max(rearClearance[b],rearClearance[a]-d);
            }
        }
        skin.resize(plan.bones.size());handles.resize(skin.size());bind.resize(skin.size());
        blend.resize(cloth.size());offset.resize(cloth.size());posed.resize(cloth.size());
        correction.resize(cloth.size());sums.resize(cloth.size());
        if(sourceContact&&yawMass.empty()&&!torso.locks.empty()){
            // Use nearby body faces only as a veto. Never create another
            // contact force, read more transforms or drive a Swing joint.
            auto& h=trimGuard;
            using Key=std::tuple<P,std::array<int,4>,std::array<float,4>>;
            for(auto& p:rig.parts){
                if(p.attachment!=ExternalPart::Attachment::None||p.pmxSurface!=ExternalPart::PmxSurface::Body||
                   p.vertices.size()!=p.skin.size()||strand(p))continue;
                std::map<Key,size_t> seen;
                for(size_t j=0;j+2<p.triangles.size();j+=3){
                    bool valid=true;
                    for(int k=0;k<3&&valid;++k){
                        auto i=p.triangles[j+k];
                        if(p.vertices[i][1]<shoulder-.55f*scale){valid=false;break;}
                        auto& w=p.skin[i];
                        for(int q=0;q<4;++q)if(w.weight[q]>0&&!used.count(w.index[q]))valid=false;
                    }
                    if(!valid)continue;
                    ExternalTorso::Tri t;
                    for(int k=0;k<3;++k){
                        auto i=p.triangles[j+k];
                        auto& w=p.skin[i];auto x=p.vertices[i];
                        auto [it,fresh]=seen.emplace(Key{x,std::to_array(w.index),std::to_array(w.weight)},h.points.size());
                        if(fresh){h.samples.push_back({x,w});h.points.push_back(x);}
                        t[k]=it->second;
                    }
                    h.shell.push_back(t);
                }
            }
            if(!h.shell.empty()){
                h.build(0,h.shell.size());h.shellBounds.resize(h.shell.size());
                h.moved.resize(cloth.size());
            }
        }
    }
    // Try a coherent displacement only for residual, verified triangle
    // crossings. Include the entire transition to the unmodified locks in
    // the acceptance test. Native motion and the uncorrected pose stay fixed.
    // A tight sleeve can saturate the first correction. For residual
    // crossings only, retry from the skin pose supplied by native Swing.
    // Keep the original patch travel and protect the roll panel surface.
    template<bool FromPose=false,class Project>
    void relaxResidual(size_t initialTorso,size_t initialSleeve,Project project){
        if(sleeves.tree.empty()||torso.locks.empty())return;
        using Tri=ExternalTorso::Tri;
        const auto& lockFaces=sleeves.locks;auto& final=sleeves.moved;
        auto hits=[&](ExternalTorso& m,const Tri& t){
            return !m.tree.empty()&&m.hit(0,t,m.bounds(final,t),14,scale);
        };
        // Rollback of an earlier patch can leave the BVH query positions stale.
        for(size_t i=0;i<cloth.size();++i)final[i]=point(blend[i],add(cloth[i].rest,offset[i]));
        torso.moved=final;
        if constexpr(FromPose)rollShell.moved=final;
        constexpr int span=FromPose?6:5;
        std::vector<unsigned char> ring(cloth.size(),span),visited(lockFaces.size());
        std::vector<size_t> patch,affected;
        const auto startS=sleeves.remainingHits,startT=torso.remainingHits;
        size_t needS=sleeves.remainingHits-initialSleeve,needT=torso.remainingHits-initialTorso;
        for(auto& t:lockFaces){
            bool a=needS&&hits(sleeves,t),b=needT&&hits(torso,t);
            if(a||b)for(auto i:t)if(ring[i]){ring[i]=0;patch.push_back(i);}
            needS-=a;needT-=b;
            if(!needS&&!needT)break;
        }
        if(needS||needT||patch.empty())return;
        // Fade over the outer rings. Solve disconnected regions independently.
        for(size_t j=0;j<patch.size();++j){
            auto i=patch[j];
            if(ring[i]+1<span)for(auto f:sleeves.adjacent[i])for(auto v:lockFaces[f])
                if(ring[v]==span){ring[v]=ring[i]+1;patch.push_back(v);}
        }
        std::vector<std::pair<size_t,size_t>> around;
        for(auto [i,j]:edges)if(ring[i]<span||ring[j]<span)around.emplace_back(i,j);
        std::vector<unsigned char> taken(cloth.size());
        std::vector<size_t> island;
        size_t budget=FromPose?820:384,checks=FromPose?6500:3072;
        correction=offset;
        for(auto seed:patch){
            if(taken[seed])continue;
            taken[seed]=1;island.clear();island.push_back(seed);affected.clear();
            size_t countS=0,countT=0;
            for(size_t j=0;j<island.size();++j){
                for(auto f:sleeves.adjacent[island[j]])if(!visited[f]){
                    visited[f]=1;affected.push_back(f);
                    countS+=hits(sleeves,lockFaces[f]);countT+=hits(torso,lockFaces[f]);
                    for(auto v:lockFaces[f])if(ring[v]<span&&!taken[v]){taken[v]=1;island.push_back(v);}
                }
            }
            if(!countS&&!countT){for(auto i:island)taken[i]=2;continue;}
            if constexpr(FromPose){
                bool active=false;
                for(auto f:affected)if(hits(rollShell,lockFaces[f])){active=true;break;}
                if(active){for(auto i:island)taken[i]=2;continue;}
            }
            if(affected.size()>budget||affected.size()>checks)break;
            if(countS>sleeves.remainingHits-initialSleeve||countT>torso.remainingHits-initialTorso)break;
            budget-=affected.size();
            // Use the same edge thresholds as the independent strand replay.
            // Compare uncorrected and corrected triangle winding in posed space.
            struct Quality {size_t flips{},stretch{};float excess{},travel{};};
            auto measure=[&](const Quality* limit=nullptr){
                Quality q{};
                for(auto f:affected){
                    auto& t=lockFaces[f];
                    auto normal=[&](const auto& pts){return cross(sub(pts[t[1]],pts[t[0]]),sub(pts[t[2]],pts[t[0]]));};
                    auto n=normal(posed);
                    q.flips+=dot(n,n)>1.e-12f&&dot(n,normal(final))<0;
                    if(limit&&q.flips>limit->flips)return q;
                }
                for(auto [i,j]:around){
                    auto d=sub(posed[i],posed[j]);float len=std::sqrt(dot(d,d));if(len<.010f)continue;
                    auto v=sub(final[i],final[j]);float now=std::sqrt(dot(v,v));
                    q.stretch+=now>1.2f*len;q.excess=std::max(q.excess,now-len);
                    if(limit&&(q.stretch>limit->stretch||q.excess>limit->excess))return q;
                }
                for(auto i:island)q.travel=std::max(q.travel,dot(offset[i],offset[i]));
                return q;
            };
            struct EdgeCap {size_t i,j;float cap;};
            std::vector<EdgeCap> local;
            if constexpr(FromPose)for(auto [i,j]:around)
                if(taken[i]==1||taken[j]==1){
                    auto from=sub(posed[j],posed[i]);
                    local.push_back({i,j,std::sqrt(dot(from,from))*1.09f+.0005f*scale});
                }
            auto before=measure();
            // The capsule and body solvers have finished using their scratch buffers.
            auto& saved=correction;auto& accepted=sums;
            for(auto i:island)accepted[i]=offset[i];
            auto& delta=torso.shift;
            for(auto i:island)delta[i]=sub(final[i],posed[i]);
            if constexpr(!FromPose)for(int pass=0;pass<3;++pass){
                for(auto i:island){
                    P sum{};int count=0;
                    for(auto f:sleeves.adjacent[i])for(auto v:lockFaces[f])if(i!=v&&ring[v]<span){
                        sum=add(sum,delta[v]);++count;
                    }
                    if(count)delta[i]=add(mul(delta[i],.45f),mul(sum,.55f/count));
                }
            }
            if constexpr(!FromPose)for(auto i:island)delta[i]=sub(delta[i],sub(final[i],posed[i]));
            // Sample directions in the moving arm frame, independent of stage rotation.
            P radial{},along{},tangent{};
            if constexpr(FromPose){
                P contactCenter{};size_t n=0;
                for(auto i:island)if(!ring[i]){contactCenter=add(contactCenter,posed[i]);++n;}
                contactCenter=mul(contactCenter,1.f/std::max<size_t>(1,n));
                float bestDist=1.e10f;
                for(auto& arm:arms){
                    auto a=point(skin[arm.a],arm.start),b=point(skin[arm.b],arm.end);
                    auto r=sub(contactCenter,closest(contactCenter,a,b));
                    if(dot(r,r)>=bestDist)continue;
                    bestDist=dot(r,r);along=unit(sub(b,a));tangent=unit(cross(along,r));radial=cross(tangent,along);
                }
            }
            size_t bestS=countS,bestT=countT;
            // Smooth first, then probe axis, corner and diagonal directions.
            // Budget both shape rejections and actual BVH queries.
            constexpr int order[]{13,12,14,10,16,4,22,0,2,6,8,18,20,24,26,1,3,5,7,9,11,15,17,19,21,23,25};
            constexpr float steps[]{.002f,.004f,.008f,.012f};
            constexpr size_t levels=FromPose?2:4;
            size_t cost=(affected.size()+3)/4;
            for(size_t attempt=0;attempt<std::size(order)*levels&&bestS+bestT;++attempt){
                if(checks<affected.size()+cost)break;
                checks-=cost;
                int k=order[attempt/levels];
                if constexpr(FromPose)if(attempt==1)continue; // zero direction has no second radius
                auto axis=unit({float(k%3-1),float(k/3%3-1),float(k/9-1)});
                if constexpr(FromPose)if(dot(radial,radial)>.95f)
                    axis=add(add(mul(radial,axis[0]),mul(along,axis[1])),mul(tangent,axis[2]));
                auto step=attempt%levels;
                float w=steps[step]*scale;
                for(auto i:island){
                    offset[i]=saved[i];
                    if constexpr(FromPose){
                        float radius=std::sqrt(before.travel)*(step?.55f:.95f);
                        auto movement=sub(mul(axis,radius),delta[i]);
                        final[i]=add(add(posed[i],delta[i]),mul(movement,1-float(ring[i])/span));
                    }else{
                        auto dir=add(mul(axis,w),mul(delta[i],step?.7f:0.f));
                        float n=std::sqrt(dot(dir,dir));
                        if(n>.012f*scale)dir=mul(dir,.012f*scale/n);
                        torso.moved[i]=final[i]=project(i,mul(dir,1-.2f*ring[i]));
                    }
                }
                if constexpr(FromPose){
                    // Project excessive edge extension before applying the original
                    // capsule constraints, including the transition to pinned hair.
                    for(int pass=0;pass<3;++pass)for(auto [i,j,cap]:local){
                        auto to=sub(final[i],final[j]);float len=std::sqrt(dot(to,to));
                        if(len<=cap)continue;
                        auto diff=mul(to,(len-cap)/len);
                        if(ring[i]<span)final[i]=add(final[i],mul(diff,ring[j]<span?-.5f:-1.f));
                        if(ring[j]<span)final[j]=add(final[j],mul(diff,ring[i]<span?.5f:1.f));
                    }
                    for(auto i:island){
                        auto dir=sub(sub(final[i],posed[i]),delta[i]);
                        rollShell.moved[i]=torso.moved[i]=final[i]=project(i,dir);
                    }
                }
                auto q=measure(&before);
                if(q.flips>before.flips||q.stretch>before.stretch||q.excess>before.excess||q.travel>before.travel+1.e-9f)continue;
                size_t a=0,b=0;
                for(size_t j=0;j<affected.size();++j){
                    --checks;
                    auto f=affected[j];
                    size_t prior=a+b;
                    a+=hits(sleeves,lockFaces[f]);b+=hits(torso,lockFaces[f]);
                    // Test blocking faces first on the next attempt.
                    if(a+b>prior&&prior<j)std::swap(affected[prior],affected[j]);
                    if(a>bestS||b>bestT||a+b>=bestS+bestT)break;
                }
                if(a>bestS||b>bestT||a+b>=bestS+bestT)continue;
                if constexpr(FromPose){
                    bool blocked=false;
                    for(auto f:affected)if(hits(rollShell,lockFaces[f])){blocked=true;break;}
                    if(blocked)continue;
                }
                bestS=a;bestT=b;
                for(auto i:island)accepted[i]=offset[i];
            }
            for(auto i:island){
                taken[i]=2;offset[i]=accepted[i];torso.moved[i]=final[i]=point(blend[i],add(cloth[i].rest,offset[i]));
            }
            if constexpr(FromPose)for(auto i:island)rollShell.moved[i]=final[i];
            sleeves.remainingHits-=countS-bestS;
            torso.remainingHits-=countT-bestT;
        }
        // Avoid moving hair for marginal gains. Verify the entire pose,
        // including any contacts on neighbouring islands left unchanged.
        const size_t total=startS-initialSleeve+startT-initialTorso;
        const size_t removed=startS-sleeves.remainingHits+startT-torso.remainingHits;
        if(removed*3<total){
            sleeves.remainingHits=startS;torso.remainingHits=startT;
            offset.swap(correction);
            for(auto i:patch)torso.moved[i]=final[i]=point(blend[i],add(cloth[i].rest,offset[i]));
            if constexpr(FromPose)for(auto i:patch)rollShell.moved[i]=final[i];
        }
    }


    // Swing supplies the limb pose. Sleeve panels on the roll and bend
    // helpers may never enter either main-bone capsule. Only move a lock
    // that crosses their actual surface, keeping the sleeve on its driver.
    void refitRoll(){
        rollShell.skinShell(*this);
    }
    // Small changes on crowded frames can merely uncover a neighbouring
    // crossing. Require a local majority and at least half the overall contacts
    // before moving hair on a densely layered sleeve.
    static bool acceptRoll(size_t initial,size_t remaining){
        if(remaining>=initial)return false;
        auto removed=initial-remaining;
        return !remaining||(removed>=6&&removed>=remaining);
    }
    static bool samePanel(const ExternalTorso::Tri& a,const ExternalTorso::Tri& b){
        for(auto i:a)for(auto j:b)if(i==j)return true;
        return false;
    }
    // First run the small native correction unchanged. When contacts remain,
    // solve in the current bent arm frame. Only the first pass updates rawHits.
    // Follow-up passes operate only on verified residual patches,
    // using the two native arm segments and the posed sheet as a frame.
    template<bool Wrap=false,bool Local=false,bool Swing=false,class Project>
    void releaseRoll(Project project,bool checked,size_t mainContacts=0,bool primary=false,bool rescue=false,
                     std::vector<size_t>* rollSeeds=nullptr,bool prepared=false){
        static_assert((!Local||Wrap)&&(!Swing||Local));
        if constexpr(Swing){
            if(transfer.size()!=cloth.size())return;
        }else if(primary)return;
        auto& h=primary?sleeves:rollShell;
        auto& other=primary?rollShell:sleeves;
        if(h.tree.empty())return;
        if constexpr(!Wrap)if(!prepared)refitRoll();
        auto& x=h.moved;
        for(size_t i=0;i<x.size();++i)x[i]=point(blend[i],add(cloth[i].rest,offset[i]));
        // A failed proposal restores every offset and leaves the posed roll
        // shell untouched. Its original ordered crossing list then remains
        // exact for the next retry in this solve, regardless of patch width.
        std::vector<size_t> fresh;
        auto& seeds=rollSeeds&&!primary?*rollSeeds:fresh;
        if constexpr(!Wrap)seeds.clear();
        if(seeds.empty())h.remember(x,seeds);
        if constexpr(!Wrap){h.rawHits+=seeds.size();h.remainingHits+=seeds.size();}
        if(seeds.size()>h.remainingHits)return;
        const size_t prior=h.remainingHits-seeds.size();
        if(seeds.empty()||(!rescue&&seeds.size()>180))return;
        if(!checked)sleeves.skinShell(*this);
        other.moved=torso.moved=x;
        // Establish the outward direction from the live arm axes. Fade
        // across adjacent triangles to avoid a kink at a fixed lock.
        std::vector<std::pair<P,P>> axes;
        for(auto& a:rollAxes)axes.push_back({point(skin[a.a],a.start),point(skin[a.b],a.end)});
        const int width=rescue?4:primary?7:Swing?4:Local?6:5;
        std::vector<unsigned char> ring(x.size(),width),seen(h.locks.size());
        std::vector<size_t> patch,facesToCheck;
        for(auto f:seeds)for(auto i:h.locks[f])if(ring[i]){
            ring[i]=0;patch.push_back(i);
        }
        for(size_t j=0;j<patch.size();++j){
            auto i=patch[j];
            if(ring[i]+1<width)for(auto f:h.adjacent[i])for(auto v:h.locks[f])if(ring[v]==width){
                ring[v]=ring[i]+1;patch.push_back(v);
            }
        }
        float bound=0;
        for(auto v:offset)bound=std::max(bound,dot(v,v));
        for(auto i:patch)correction[i]=offset[i];
        // The two follow-up passes can use a larger local motion budget for
        // partial clearance. The normal projection and peak guards still apply.
        const float allowance=(Swing?.044f:Local?.036f:Wrap?.032f:.008f)*scale;
        const float targetBound=std::max(bound,allowance*allowance);
        const float appliedLimit=(Swing?.038f:Wrap?.032f:.0135f)*scale;
        std::vector<std::pair<size_t,size_t>> around;
        for(auto e:edges)if(ring[e.first]<width||ring[e.second]<width)around.push_back(e);
        std::vector<unsigned char> taken(x.size());
        std::vector<size_t> island;
        size_t budget=1600,released=0;
        for(auto seed:patch){
            if(taken[seed])continue;
            island.clear();island.push_back(seed);taken[seed]=1;facesToCheck.clear();
            std::vector<size_t> originalFaces;
            size_t before=0,deep=0;float span=0;P axis{};
            for(size_t j=0;j<island.size();++j){
                auto i=island[j];
                if(!ring[i]){
                    float best=1e6f;P normal{};
                    for(auto& [a,b]:axes){
                        auto dir=sub(x[i],closest(x[i],a,b));auto d=dot(dir,dir);
                        if(d<best){best=d;normal=dir;}
                    }
                    axis=add(axis,unit(normal));
                }
                for(auto f:h.adjacent[i])if(!seen[f]){
                    seen[f]=1;facesToCheck.push_back(f);
                    auto& tri=h.locks[f];float depth=0;
                    size_t face=h.savedReceiver(f,x);
                    if(face!=SIZE_MAX){
                        depth=h.penetration(face,tri,x);
                        ++before;deep+=depth>=.005f*scale;span+=depth;
                    }
                    if constexpr(Wrap)originalFaces.push_back(face);
                    for(auto v:h.locks[f])if(ring[v]<width&&!taken[v]){taken[v]=1;island.push_back(v);}
                }
            }
            if(!before||facesToCheck.size()>budget){for(auto i:island)taken[i]=2;continue;}
            budget-=facesToCheck.size();
            struct Limits {size_t flips{},stretch{},arms{},body{};float excess{};};
            auto quality=[&](const std::vector<P>& positions,const Limits* trial=nullptr){
                Limits q{};
                for(auto f:facesToCheck){
                    auto t=h.locks[f];
                    auto n=[&](const auto& v){return cross(sub(v[t[1]],v[t[0]]),sub(v[t[2]],v[t[0]]));};
                    auto orig=n(posed);
                    q.flips+=dot(orig,orig)>1.e-12f&&dot(orig,n(positions))<0;
                    // All limits grow monotonically. Pass 14 only queries
                    // geometry, so a failed trial needs no further queries.
                    if(trial&&q.flips>trial->flips)return q;
                    auto box=h.bounds(positions,t);
                    q.arms+=!other.tree.empty()&&other.firstHit(0,t,box,positions)!=SIZE_MAX;
                    if(trial&&q.arms)return q;
                    q.body+=!torso.tree.empty()&&torso.firstHit(0,t,box,positions)!=SIZE_MAX;
                    // Any torso crossing rejects the baseline. A proposed
                    // move must additionally be completely clear of arms.
                    if(q.body)return q;
                }
                for(auto [i,j]:around){
                    if(rescue&&taken[i]!=1&&taken[j]!=1)continue;
                    auto a=sub(posed[i],posed[j]),b=sub(positions[i],positions[j]);
                    float length=std::sqrt(dot(a,a));if(length<.01f)continue;
                    float now=std::sqrt(dot(b,b));
                    q.stretch+=now>1.2f*length;q.excess=std::max(q.excess,now-length);
                    if(trial&&(q.stretch>trial->stretch||q.excess>std::max(trial->excess,.0006f*scale)))return q;
                }
                return q;
            };
            std::vector<unsigned char> connected;
            if constexpr(Local){
                // Reject an apparent improvement that jumps to a disconnected garment layer.
                connected.resize(h.points.size());
                for(auto f:originalFaces)if(f!=SIZE_MAX)for(auto k:h.shell[f])connected[k]=1;
            }
            auto base=quality(x);
            // Main sleeve contacts may only be removed together with the roll
            // contacts. Never accept a new main hit or an unaccounted overlap.
            if(base.body||released>mainContacts||(base.arms&&(!Local||base.arms>mainContacts-released))){
                for(auto i:island)taken[i]=2;
                continue;
            }
            for(auto i:island)sums[i]=offset[i];
            size_t least=before;
            auto direction=unit(axis);
            // Diffuse only the difference from the native pose. No frame
            // history is carried across cuts, seeks or a change of cast.
            if constexpr(!Wrap)for(auto i:island)x[i]=sub(point(blend[i],add(cloth[i].rest,correction[i])),posed[i]);
            if constexpr(!Wrap)for(int iter=0;iter<3;++iter){
                for(auto i:island){
                    auto mean=P{};int total=0;
                    for(auto f:h.adjacent[i])for(auto v:h.locks[f])if(v!=i){
                        if(ring[v]<width)mean=add(mean,x[v]);
                        ++total;
                    }
                    h.shift[i]=add(mul(x[i],.35f),mul(mean,.65f/std::max(1,total)));
                }
                for(auto i:island)x[i]=h.shift[i];
            }
            // The posed mesh and island membership stay fixed for all
            // candidates. Retain the original edge order and cap arithmetic.
            struct EdgeLimit {size_t i,j;float cap,squared;};
            std::vector<EdgeLimit> local;
            for(auto [i,j]:around)if(taken[i]==1||taken[j]==1){
                float cap;
                if constexpr(Wrap){
                    auto v=sub(posed[i],posed[j]);
                    cap=std::sqrt(dot(v,v))+.00015f*scale;
                }else{
                    auto v=sub(posed[j],posed[i]);
                    cap=std::sqrt(dot(v,v))*1.08f+.0004f*scale;
                }
                local.push_back({i,j,cap,cap*cap});
            }
            // Each point uses its own closest segment. When the elbow bends,
            // a single translation of an entire lock can miss the second arm segment.
            struct Arc{P radial;float radius;};
            std::vector<Arc> arc;
            std::vector<P> starts(island.size()),restored;
            for(size_t j=0;j<island.size();++j){
                auto i=island[j];
                starts[j]=point(blend[i],add(cloth[i].rest,correction[i]));
            }
            if constexpr(Swing)restored.resize(island.size());
            if constexpr(Wrap){
                arc.resize(island.size());
                for(size_t j=0;j<island.size();++j){
                    auto i=island[j];
                    auto p=starts[j];
                    if constexpr(Swing){
                        // A temporary transfer of chest weight to the nearest native
                        // rear chain. Both matrices include inverse bind. The delta
                        // vanishes in the rest pose and never edits the skin buffer.
                        auto w=transfer[i];auto rest=cloth[i].rest;
                        if(w.hair>=0)restored[j]=mul(sub(point(skin[w.hair],rest),point(skin[w.spine],rest)),w.weight);
                    }
                    float best=1e6f;
                    for(auto& [a,b]:axes){
                        auto dir=sub(p,closest(p,a,b));auto d=dot(dir,dir);
                        if(d<best){best=d;arc[j]={unit(dir),std::sqrt(d)};}
                    }
                }
            }
            if constexpr(Swing){
                if(!primary&&std::none_of(restored.begin(),restored.end(),[](P p){return dot(p,p)>1.e-10f;})){
                    for(auto i:island)taken[i]=2;
                    continue;
                }
            }
            P tangent{},back{},sheet{},crease{},side{};
            bool bent=false;
            if constexpr(Wrap){
                P mid{};size_t total=0;
                for(auto i:island)if(!ring[i]){back=add(back,col(blend[i],8));mid=add(mid,posed[i]);++total;}
                mid=mul(mid,1.f/std::max<size_t>(1,total));
                back=mul(unit(back),-1.f);
                if constexpr(Local){
                    // Estimate the dominant sheet normal from the actual skinned contacts.
                    // Projecting twice avoids cancellation between opposite windings.
                    P p=back;
                    for(int iter=0;iter<2;++iter){
                        P c{};
                        for(size_t e=0;e<originalFaces.size();++e){
                            if(originalFaces[e]==SIZE_MAX)continue;
                            auto& f=h.locks[facesToCheck[e]];
                            auto a=unit(cross(sub(x[f[1]],x[f[0]]),sub(x[f[2]],x[f[0]])));
                            c=add(c,mul(a,dot(a,p)));
                        }
                        p=unit(c);
                    }
                    sheet=p;
                    // Build a crease frame at the closest flexed native elbow.
                    float best=.26f*.26f*scale*scale;
                    for(size_t j=1;j<axes.size();++j){
                        if(rollAxes[j-1].b!=rollAxes[j].a)continue;
                        auto [a,e]=axes[j-1];auto [b,c]=axes[j];
                        auto diff=sub(mid,e);auto dist=dot(diff,diff);
                        if(dist>=best)continue;
                        auto up=unit(sub(e,a)),down=unit(sub(c,b));
                        if(dot(up,down)>.5f)continue;
                        best=dist;bent=true;
                        crease=unit(sub(up,down));side=unit(cross(up,down));
                        if(dot(side,back)<0)side=mul(side,-1.f);
                    }
                }
                float nearest=1.e9f;
                for(auto& [a,b]:axes){
                    auto v=sub(mid,closest(mid,a,b));
                    if(dot(v,v)>=nearest)continue;
                    nearest=dot(v,v);tangent=unit(cross(direction,sub(b,a)));
                }
            }
            struct PoseFace {P n;float area;};
            std::vector<PoseFace> poseNormals;
            if constexpr(Wrap){
                poseNormals.reserve(facesToCheck.size());
                for(auto f:facesToCheck){
                    auto& t=h.locks[f];
                    auto n=cross(sub(posed[t[1]],posed[t[0]]),sub(posed[t[2]],posed[t[0]]));
                    poseNormals.push_back({n,dot(n,n)});
                }
            }
            // Probe radial clearances first, then the tangent plane shared by
            // the strand. A coherent slide can free a wide curl at the elbow.
            constexpr float radii[]{.035f,.040f,.045f,.050f,.055f};
            constexpr float planes[]{.035f,.045f,.050f};
            constexpr std::array<std::pair<float,float>,10> steps{{
                    {0.f,1.f},{0.f,0.f},{.006f,.5f},{.012f,.5f},{-.006f,.5f},{-.012f,.5f},
                    {.005f,1.f},{.012f,1.f},{-.005f,1.f},{-.012f,1.f}}};
            constexpr size_t limit=std::size(radii)+std::size(planes);
            constexpr int lateral[]{-2,-2,-1,-1,0,1,1,2,2};
            constexpr size_t trials=Swing?8:Local?32:Wrap?limit+std::size(lateral)+2:std::size(steps);
            // A narrower patch separates nearby locks at crowded elbows.
            // Keep the same face budget and try a short lift first.
            auto initialize=[&](size_t trial,auto write) noexcept{
                P slide{};
                if constexpr(Wrap&&!Local)if(trial>=limit){
                    // Prefer a shorter move when both clear the same faces.
                    constexpr float extent[]{.014f,.026f,.014f,.026f,.026f,.014f,.026f,.014f,.026f};
                    auto probe=trial-limit;
                    if(probe<std::size(lateral))slide=mul(unit(add(direction,mul(tangent,.65f*lateral[probe]))),extent[probe]*scale);
                    // Back locks can be weighted to the spine, far outside the arm axis.
                    else slide=mul(probe==std::size(lateral)?back:unit(add(back,direction)),.027f*scale);
                }
                for(size_t j=0;j<island.size();++j){
                    auto i=island[j];
                    auto startPoint=starts[j];
                    P delta{};
                    if constexpr(!Wrap){
                        auto [step,pull]=steps[trial];
                        auto drift=sub(posed[i],startPoint);
                        delta=add(mul(direction,step*scale),add(drift,mul(h.shift[i],pull)));
                        auto size=std::sqrt(dot(delta,delta));
                        delta=mul(delta,(1.f-.19f*ring[i])*std::min(1.f,.012f*scale/std::max(size,1.e-7f)));
                    }else{
                        auto [radial,radius]=arc[j];
                        if constexpr(Swing){
                            // Each axis gets both signs and two fractions of the
                            // transferable weight. Use a wider fan on the main sleeve.
                            P axisHint{};
                            switch(trial/4){
                                case 0:axisHint=sheet;break;
                                case 1:axisHint=direction;break;
                                case 2:axisHint=back;break;
                                case 3:axisHint=tangent;break;
                                case 4:axisHint=radial;break;
                                case 5:axisHint=unit(add(back,direction));break;
                                default:axisHint=unit(sub(direction,tangent));break;
                            }
                            float sign=trial%4<2?1.f:-1.f;
                            float length=primary?(trial%2?.025f:.044f):.036f;
                            auto native=mul(restored[j],trial%2?.16f:.06f);
                            delta=add(native,mul(axisHint,sign*length*scale));
                        }else if constexpr(Local){
                            constexpr float lifts[]={.016f,.029f};
                            constexpr float shortLifts[]={.008f,.027f};
                            auto step=(rescue?shortLifts:lifts)[trial%2]*scale;
                            P dir{};
                            switch(trial/2){
                                case 0:dir=sheet;break;
                                case 1:dir=mul(sheet,-1.f);break;
                                case 2:dir=back;break;
                                case 3:dir=radial;break;
                                case 4:dir=direction;break;
                                case 5:dir=unit(add(radial,mul(direction,2.f)));break;
                                case 6:dir=unit(add(direction,tangent));break;
                                case 7:dir=unit(sub(direction,tangent));break;
                                case 8:dir=tangent;break;
                                case 9:dir=mul(tangent,-1.f);break;
                                case 10:dir=unit(add(back,direction));break;
                                case 11:dir=crease;break;
                                case 12:dir=side;break;
                                case 13:dir=unit(add(side,crease));break;
                                case 14:dir=unit(sub(side,crease));break;
                                default:dir=unit(add(back,crease));break;
                            }
                            delta=mul(dir,step);
                        }else if(trial>=limit)delta=slide;
                        else{
                            bool curved=trial<std::size(radii);
                            auto dir=curved?radial:direction;
                            float projection=dot(radial,dir)*radius;
                            float target=(curved?radii[trial]:planes[trial-std::size(radii)])*scale;
                            if(curved){
                                auto side=std::max(0.f,radius*radius-projection*projection);
                                target=std::sqrt(std::max(0.f,target*target-side));
                            }
                            delta=mul(dir,std::clamp(target-projection,0.f,.030f*scale));
                        }
                        delta=mul(delta,1.f-(rescue?.24f:primary?.125f:Swing?.185f:Local?.145f:.19f)*ring[i]);
                    }
                    write(i,add(startPoint,delta));
                }
            };
            auto serial=[&](size_t trial,std::vector<P>& trialPose) noexcept{
                initialize(trial,[&](size_t i,P v){trialPose[i]=v;});
                for(int pass=0;pass<(Local?10:Wrap?6:2);++pass){
                    bool projected=false;
                    for(const auto& [i,j,cap,squared]:local){
                        auto to=sub(trialPose[i],trialPose[j]);float d=dot(to,to);
                        // Strict inequality leaves rounding ties on the
                        // original sqrt path. Caps are nonnegative lengths.
                        if(d<squared)continue;
                        float len=std::sqrt(d);
                        if(len<=cap)continue;
                        projected=true;
                        auto diff=mul(to,(len-cap)/len);
                        if(taken[i]==1)trialPose[i]=sub(trialPose[i],mul(diff,taken[j]==1?.5f:1.f));
                        if(taken[j]==1)trialPose[j]=add(trialPose[j],mul(diff,taken[i]==1?.5f:1.f));
                    }
                    if(!projected)break; // Repeating this pass cannot change trialPose.
                }
                // Restore a small positive signed area on folded triangles by
                // projecting along the gradient at each unpinned vertex.
                if constexpr(Wrap)for(int pass=0;pass<2;++pass)for(size_t e=0;e<facesToCheck.size();++e){
                    auto f=facesToCheck[e];
                    auto& t=h.locks[f];auto a=t[0],b=t[1],c=t[2];
                    const auto& [n,area]=poseNormals[e];
                    if(area<1.e-12f)continue;
                    float amount=.15f*area-dot(n,cross(sub(trialPose[b],trialPose[a]),sub(trialPose[c],trialPose[a])));
                    if(amount<=0)continue;
                    P grads[]{cross(sub(trialPose[b],trialPose[c]),n),cross(sub(trialPose[c],trialPose[a]),n),cross(sub(trialPose[a],trialPose[b]),n)};
                    float denom=0;for(int corner=0;corner<3;++corner)if(taken[t[corner]]==1)denom+=dot(grads[corner],grads[corner]);
                    if(denom<1.e-19f)continue;
                    for(int corner=0;corner<3;++corner)if(taken[t[corner]]==1)trialPose[t[corner]]=add(trialPose[t[corner]],mul(grads[corner],amount/denom));
                }
            };
            auto evaluate=[&](std::vector<P>& trialPose,std::vector<P>& result,size_t threshold,auto read) noexcept{
                bool valid=true,extends=false;
                for(size_t idx=0;idx<island.size();++idx){
                    auto i=island[idx];
                    auto delta=sub(read(i),starts[idx]);
                    auto size=std::sqrt(dot(delta,delta));
                    const float cap=(Swing?.037f:Wrap?.031f:.013f)*scale;
                    if(size>cap)delta=mul(delta,cap/size);
                    auto& value=result[idx];
                    value=correction[i];
                    if constexpr(ContactSearch::isolated<Project>)trialPose[i]=project.trial(i,delta,value);
                    else{
                        offset[i]=value;
                        trialPose[i]=project(i,delta);
                        value=offset[i];
                    }
                    auto applied=sub(value,correction[i]);
                    extends|=dot(value,value)>bound+1.e-9f;
                    valid&=dot(value,value)<=targetBound+1.e-9f&&dot(applied,applied)<=appliedLimit*appliedLimit;
                    // Rejected trials restore the entire island before retry.
                    if(!valid)break;
                }
                if(!valid)return threshold;
                // A small reduction can still drag a shallow crossing
                // into a deep one. Reject both kinds of trade.
                size_t count=0,nextDeep=0,retained=0;
                float nextSpan=0;
                auto reject=[&]{
                    if(count>=threshold||nextDeep>deep||nextSpan>span)return true;
                    if constexpr(Swing){
                        if(primary)return 5*count>3*before;
                        // A large lock sliding across layers can expose more of
                        // the original crossing even if the total count drops.
                        return before>=24?5*count>2*before:2*count>before;
                    }else if constexpr(Local){
                        // A bent elbow can trap one broad sheet on two arm segments.
                        // Allow partial clearance there only with the same depth,
                        // connected surface and deformation guards as a full release.
                        if(rescue)return 4*count>3*before;
                        if(bent&&before>=10)return 5*count>3*before;
                        return before>=24?20*count>9*before:2*count>before;
                    }else return Wrap?5*count>2*before:2*count>=before;
                };
                for(size_t trialFace=0;trialFace<facesToCheck.size();++trialFace){
                    auto f=facesToCheck[trialFace];size_t face=SIZE_MAX;
                    auto& tri=h.locks[f];float depth=0;
                    face=h.firstHit(0,tri,h.bounds(trialPose,tri),trialPose);
                    if(face==SIZE_MAX)continue;
                    depth=h.penetration(face,tri,trialPose);
                    if constexpr(Local){
                        auto receiver=h.shell[face];
                        if(!connected[receiver[0]]&&!connected[receiver[1]]&&!connected[receiver[2]]){count=threshold;break;}
                    }
                    if constexpr(Wrap){
                        size_t old=originalFaces[trialFace];
                        if(old!=SIZE_MAX)retained+=samePanel(h.shell[old],h.shell[face]);
                    }
                    nextDeep+=depth>=.005f*scale;nextSpan+=depth;
                    ++count;
                    if(reject())break;
                }
                // A partial slide can simply move the crossing to the outer
                // layer of a coat. Require continuity on the sleeve surface.
                if(reject()||(Local?(count*3>before&&!retained):Wrap?3*retained<count:count&&extends))return threshold;
                auto q=quality(trialPose,&base);
                if(q.arms||q.body||q.flips>base.flips||q.stretch>base.stretch||q.excess>std::max(base.excess,.0006f*scale))return threshold;
                return count;
            };
            const size_t end=rescue?14:primary?28:trials;
            struct Lane {
                std::vector<P> positions,delta,accepted;
#if defined(_M_X64) || defined(__SSE2__)
                std::unique_ptr<ContactSearch::Quad[]> packed;
#endif
            };
            // Trial positions, offsets and scores are private. The edge and
            // signed-area projections retain the serial order within a trial.
            size_t lanes=1;
            if constexpr(ContactSearch::isolated<Project>)
                if(end*local.size()>=1600)lanes=ContactSearch::width;
            // Only wrap trials share the two signed-area passes. Group consecutive
            // directions into one score. The earliest strict minimum still wins.
#if defined(_M_X64) || defined(__SSE2__)
            const bool simd=Wrap&&ContactSearch::width>1&&ContactSearch::isolated<Project>&&local.size()>=140;
            const size_t groupSize=simd?4:1;
#else
            constexpr size_t groupSize=1;
#endif
            std::array<Lane,ContactSearch::width> states;
            for(size_t j=0;j<lanes;++j){
                auto& lane=states[j];
                if(lanes>1)lane.positions=x;
                lane.delta.resize(island.size());
                lane.accepted.resize(island.size());
#if defined(_M_X64) || defined(__SSE2__)
                if(simd){
                    // All four lanes of mobile nodes are filled by initialize().
                    // Stationary neighbours are fixed for this entire island.
                    lane.packed.reset(new ContactSearch::Quad[x.size()]);
                    auto q=lane.packed.get();
                    for(auto f:facesToCheck)for(auto i:h.locks[f])if(taken[i]!=1)q[i]=ContactSearch::Quad::splat(x[i]);
                    for(auto& e:local)for(auto i:{e.i,e.j})if(taken[i]!=1)q[i]=ContactSearch::Quad::splat(x[i]);
                }
#endif
            }
            auto probe=[&](size_t begin,size_t last){
                const auto groups=(last-begin+groupSize-1)/groupSize;
                auto choice=ContactSearch::choose(lanes,0,groups,least,false,
                    [&](size_t index,size_t trial,size_t cap) noexcept{
                        auto& lane=states[index];
                        auto& positions=lanes==1?x:lane.positions;
                        auto first=begin+trial*groupSize;
                        auto score=[&](auto read){
                            auto count=evaluate(positions,lane.delta,cap,read);
                            if(count<cap){lane.accepted.swap(lane.delta);cap=count;}
                        };
#if defined(_M_X64) || defined(__SSE2__)
                        if(auto q=lane.packed.get()){
                            // A partial group duplicates the last input only for
                            // projection. Never score or accept its padding.
                            for(size_t k=0;k<4;++k)
                                initialize(std::min(first+k,last-1),[&](size_t i,P v){q[i].set(k,v);});
                            ContactSearch::relaxTrials(q,local,poseNormals,facesToCheck,h,taken,Local?10:6);
                            for(size_t k=0;k<4&&first+k<last&&cap;++k)
                                score([&](size_t i){return q[i].at(k);});
                            return cap;
                        }
#endif
                        serial(first,positions);
                        score([&](size_t i){return positions[i];});
                        return cap;
                    });
                if(choice.count<least){
                    least=choice.count;
                    auto& accepted=states[choice.lane].accepted;
                    for(size_t j=0;j<island.size();++j)sums[island[j]]=accepted[j];
                }
            };
            // A successful slide suppresses the crease trials, as before.
            if constexpr(Local&&!Swing){
                probe(0,std::min<size_t>(22,end));
                if(end>22&&bent&&least==before&&before>=10)probe(22,end);
            }else probe(0,end);
            for(auto i:island){
                taken[i]=2;offset[i]=least<before?sums[i]:correction[i];
                other.moved[i]=torso.moved[i]=x[i]=point(blend[i],add(cloth[i].rest,offset[i]));
            }
            h.remainingHits-=before-least;
            if constexpr(Local)if(least<before)released+=base.arms;
        }
        const size_t remaining=h.remainingHits-prior;
        // Each rescue island already passed the local reduction, depth,
        // continuity and deformation tests. An unrelated blocked island
        // must not undo those improvements.
        const bool accept=rescue||(Swing?remaining*3<=2*seeds.size():Wrap?remaining*4<=3*seeds.size():acceptRoll(seeds.size(),remaining));
        // Commit both counters together. A failed patch restores its original offsets.
        if constexpr(Local)if(accept)other.remainingHits-=released;
        if(accept){
            // Never carry hits across an accepted change in the hair.
            seeds.clear();
        }else{
            h.remainingHits=prior+seeds.size();
            for(auto i:patch){
                offset[i]=correction[i];
                other.moved[i]=torso.moved[i]=x[i]=point(blend[i],add(cloth[i].rest,offset[i]));
            }
        }
    }

    // Solve against the posed twist and elbow surfaces, then constrain
    // the displacement field to the topology of the original Swing pose.
    template<class Project>
    void separateSurface(size_t baseline,Project project,bool refitted=false){
        auto& h=rollShell;
        if(h.tree.empty()||h.remainingHits<=baseline)return;
        // This is a second proposal for the same frame. Count the original
        // intersections once, and report only the verified final geometry.
        const auto raw=h.rawHits,remaining=h.remainingHits,contactsBefore=h.contacts;
        auto saved=offset;
        h.solve(*this,scale,project,refitted);
        h.rawHits=raw;h.remainingHits=remaining;h.contacts=contactsBefore;
        auto& x=h.moved;
        std::vector<P> initial(x.size());
        for(size_t i=0;i<x.size();++i)initial[i]=point(blend[i],add(cloth[i].rest,saved[i]));
        auto normal=[](const auto& v,const ExternalTorso::Tri& t){
            return cross(sub(v[t[1]],v[t[0]]),sub(v[t[2]],v[t[0]]));
        };
        // Keep the transition limit and triangle corners next to each
        // constraint. Both stay fixed through all relaxation/backoff passes.
        if(x.size()>UINT32_MAX||h.locks.size()>UINT32_MAX)throw std::length_error("Strand mesh size");
        struct Link {uint32_t a,b;float cap,limit2;};
        struct Face {uint32_t a,b,c,index;P n;float area;};
        std::vector<Link> links;
        std::vector<Face> faces;
        std::vector<unsigned char> ring(x.size(),5);
        std::vector<size_t> patch;
        for(size_t i=0;i<x.size();++i)if(offset[i]!=saved[i]){ring[i]=0;patch.push_back(i);}
        for(size_t j=0;j<patch.size();++j){
            auto i=patch[j];
            if(ring[i]<4)for(auto f:h.adjacent[i])for(auto k:h.locks[f])
                if(ring[k]==5){ring[k]=ring[i]+1;patch.push_back(k);}
        }
        if(patch.empty())return;
        // Constrain both the contact and the transition to stationary hair.
        for(auto [a,b]:edges)if(ring[a]<5||ring[b]<5){
            auto u=sub(posed[a],posed[b]),v=sub(initial[a],initial[b]);
            float len=std::sqrt(dot(u,u));
            float cap=std::max(std::sqrt(dot(v,v)),len+std::min(.12f*len+.00015f*scale,.0015f*scale));
            float limit=std::max(cap,len>.01f?len*1.195f:len*1.3f+.0006f*scale);
            links.push_back({uint32_t(a),uint32_t(b),cap,limit*limit+1.e-9f});
        }
        for(size_t f=0;f<h.locks.size();++f){
            auto& t=h.locks[f];
            if(ring[t[0]]==5&&ring[t[1]]==5&&ring[t[2]]==5)continue;
            auto n=normal(posed,t);
            faces.push_back({uint32_t(t[0]),uint32_t(t[1]),uint32_t(t[2]),uint32_t(f),n,std::min(.25f*dot(n,n),dot(n,normal(initial,t)))});
        }
        std::vector<unsigned char> pinned(x.size());
        auto freeVertex=[&](size_t i){return ring[i]<5&&!pinned[i];};
#if defined(_M_X64) || defined(__SSE2__)
        std::optional<ContactSearch::PackedRelax> packed;
        if(links.size()>=512&&links.size()<UINT32_MAX)packed.emplace(x.size(),links,faces);
#endif
        auto relax=[&](int passes){
#if defined(_M_X64) || defined(__SSE2__)
            if(packed)packed->apply(x,patch,freeVertex,passes);
            else
#endif
            for(int pass=0;pass<passes;++pass){
                for(const auto& [i,j,cap,limit2]:links){
                    auto v=sub(x[i],x[j]);float l=dot(v,v);
                    if(l<=cap*cap)continue;
                    auto diff=mul(v,1.f-cap/std::sqrt(l));
                    if(freeVertex(i))x[i]=sub(x[i],mul(diff,freeVertex(j)?.5f:1.f));
                    if(freeVertex(j))x[j]=add(x[j],mul(diff,freeVertex(i)?.5f:1.f));
                }
                for(const auto& [a,b,c,f,n,area]:faces){
                    float amount=area-dot(n,cross(sub(x[b],x[a]),sub(x[c],x[a])));
                    if(amount<=0)continue;
                    auto& t=h.locks[f];
                    P g[]{cross(sub(x[b],x[c]),n),cross(sub(x[c],x[a]),n),cross(sub(x[a],x[b]),n)};
                    float d=0;for(int k=0;k<3;++k)if(freeVertex(t[k]))d+=dot(g[k],g[k]);
                    if(d>1.e-20f)for(int k=0;k<3;++k)if(freeVertex(t[k]))x[t[k]]=add(x[t[k]],mul(g[k],amount/d));
                }
            }
            for(auto i:patch){
                offset[i]=saved[i];if(freeVertex(i))x[i]=project(i,sub(x[i],initial[i]));
            }
        };
        relax(16);
        // Only the helper surface may gain clearance. Back off locally
        // at seams against the torso and the main sleeve, then recheck
        // the transition back to the unchanged part of the lock.
        torso.moved=sleeves.moved=x;
        std::vector<unsigned char> backoff(x.size());
        for(int pass=0;;++pass){
            bool clean=true;
            auto mark=[&](size_t i){
                if(offset[i]!=saved[i]){backoff[i]=1;clean=false;}
            };
            for(const auto& [i,j,cap,limit2]:links){
                auto v=sub(x[i],x[j]);
                if(dot(v,v)>limit2){mark(i);mark(j);}
            }
            for(const auto& [a,b,c,f,n,area]:faces){
                auto& t=h.locks[f];
                if(offset[a]==saved[a]&&offset[b]==saved[b]&&offset[c]==saved[c])continue;
                auto box=h.bounds(x,t);
                if(dot(n,normal(x,t))<std::min(area,.05f*dot(n,n))||
                   (!torso.tree.empty()&&torso.hit(0,t,box,14,scale))||
                   (!sleeves.tree.empty()&&sleeves.hit(0,t,box,14,scale)))
                    for(auto i:t)mark(i);
            }
            if(clean)break;
            if(pass==8){
                // Roll back the connected moving region if the boundary
                // cannot be reconciled. Disjoint corrections remain valid.
                std::vector<size_t> blocked;
                for(auto i:patch)if(backoff[i])blocked.push_back(i);
                for(size_t j=0;j<blocked.size();++j)
                    for(auto f:h.adjacent[blocked[j]])for(auto i:h.locks[f])
                        if(!backoff[i]&&offset[i]!=saved[i]){backoff[i]=1;blocked.push_back(i);}
                for(auto i:blocked)offset[i]=saved[i];
                break;
            }
            for(auto i:patch)if(backoff[i]){
                backoff[i]=0;
                offset[i]=saved[i];pinned[i]=1;
                x[i]=torso.moved[i]=sleeves.moved[i]=point(blend[i],add(cloth[i].rest,offset[i]));
            }
            relax(10);torso.moved=sleeves.moved=x;
        }
        // Verify both count and penetration depth on the changed faces.
        auto measure=[&]{
            size_t count=0,deep=0;float depth=0;
            for(const auto& face:faces){
                const auto& t=h.locks[face.index];float d=0;
                if(h.hit(0,t,h.bounds(x,t),14,scale,&d)){
                    ++count;deep+=d>=.005f*scale;depth+=d;
                }
            }
            return std::tuple{count,deep,depth};
        };
        for(auto i:patch)x[i]=point(blend[i],add(cloth[i].rest,offset[i]));
        auto [after,deep,depth]=measure();
        x.swap(initial);
        auto [before,oldDeep,oldDepth]=measure();
        if(after<before&&before<=remaining-baseline&&deep<=oldDeep&&depth<=oldDepth){
            x.swap(initial);h.remainingHits-=before-after;
        }else offset.swap(saved);
        torso.moved=sleeves.moved=x;
    }

    // Restore only the yaw component of weight borrowed for bow support.
    // Work after Swing and collision repair. Scale the entire field together
    // to preserve continuity and reject any newly intersecting triangle.
    // Limit the whole segment before testing the deformed faces. Endpoint
    // tests alone can miss a lock crossing a thin shell between two samples.
    static float travelLimit(const ExternalTorso& surface,P from,P to,float clearance){
        ExternalTorso::Box box{from,from};box.include(to);
        auto d=sub(to,from);
        float limit=2;
        for(size_t node=0;node<surface.tree.size();){
            auto& branch=surface.tree[node];
            if(!box.overlaps(branch.box)){node=branch.past;continue;}
            ++node;
            if(branch.left)continue;
            for(auto i=branch.begin;i<branch.end;++i){
                if(!surface.shellBounds.empty()&&!box.overlaps(surface.shellBounds[i]))continue;
                auto& t=surface.shell[i];
                auto o=surface.points[t[0]],u=sub(surface.points[t[1]],o),v=sub(surface.points[t[2]],o);
                auto n=cross(u,v),start=sub(from,o);
                float a=dot(start,n),b=dot(d,n);
                if(b==0||a==0)continue;
                float time=-a/b;
                if(!(time>0&&time<=1&&time<limit))continue;
                auto q=mul(cross(d,start),1/b);
                float x=dot(q,v),y=-dot(q,u);
                if(x>=0&&y>=0&&x+y<=1)limit=time;
            }
        }
        return limit>1?1.f:std::max(0.f,limit-clearance/std::sqrt(dot(d,d)));
    }
    template<class Contact> void followYaw(Contact contact){
        if(yawMass.empty())return;
        struct Anchor {int id;P x{},z{};};
        Anchor anchors[]={{yawSpine},{yawLower},{yawMiddle}};
        bool moving=false;
        for(auto& a:anchors){
            if(a.id<0||(a.id!=yawSpine&&!used.contains(a.id)))continue;
            auto& spine=skin[a.id];
            auto front=inverseVector(spine,col(skin[yawHead],8));
            if(front[2]<.25f||std::abs(front[0])<.001f)continue;
            float angle=std::clamp(std::atan2(front[0],front[2]),-.45f,.45f);
            float s=std::sin(angle),c=std::cos(angle)-1;
            a.x=sub(mul(col(spine,0),c),mul(col(spine,8),s));
            a.z=add(mul(col(spine,0),s),mul(col(spine,8),c));
            moving=true;
        }
        if(!moving)return;
        auto saved=offset;
        float longest=0;
        for(size_t i=0;i<cloth.size();++i){
            if(yawMass[i]<=0){correction[i]={};continue;}
            auto v=yawLever.empty()?mul(sub(cloth[i].rest,yawPivot),yawMass[i]):yawLever[i];
            // Wing clearance can borrow support from lower torso joints.
            // Evaluate each borrowed share in its actual current frame.
            auto& w=cloth[i].w;
            P d{};float sum=0;
            for(int k=0;k<4;++k)if(w.weight[k]>0)for(auto& a:anchors)if(w.index[k]==a.id){
                d=add(d,mul(add(mul(a.x,v[0]),mul(a.z,v[2])),w.weight[k]));
                sum+=w.weight[k];
            }
            if(!(sum>0)){correction[i]={};continue;}
            d=mul(d,1/sum);
            auto q=inverseVector(blend[i],d);
            // This is authored yaw, independent of the penetration repair
            // budget. Reject singular blends before checking swept contacts.
            float length=std::sqrt(dot(q,q));
            if(!(length<=.4f*scale)){correction[i]={};continue;}
            correction[i]=q;
            auto p=point(blend[i],add(cloth[i].rest,saved[i]));
            // Approach the yaw goal from the already repaired lock. Keep
            // the original response at zero yaw and release it gradually
            // only along the subsequently verified travel.
            float unload=std::clamp(length/(.01f*scale),0.f,1.f);
            correction[i]=sub(correction[i],mul(saved[i],unload));
            // The tangent plane through the nearest capsule point bounds
            // the whole swept segment. Motion away from an arm stays free.
            auto move=sub(point(blend[i],add(cloth[i].rest,add(saved[i],correction[i]))),p);
            float limit=1;
            for(auto& a:arms){
                auto d=sub(p,closest(p,point(skin[a.a],a.start),point(skin[a.b],a.end)));
                float closing=-dot(d,move);
                if(closing<=0)continue;
                float r=std::sqrt(dot(d,d));
                limit=std::min(limit,std::max(0.f,r-a.radius)*r/closing);
            }
            correction[i]=mul(correction[i],limit);
            longest=std::max(longest,dot(correction[i],correction[i]));
        }
        if(!longest)return;
        int steps=std::clamp(int(std::ceil(std::sqrt(longest)/(.035f*scale))),1,4);
        for(auto shell:{&torso,&sleeves,&rollShell})if(!shell->tree.empty()){
            for(size_t i=0;i<shell->samples.size();++i){
                auto& a=shell->samples[i];shell->points[i]=point(matrix(a.w),a.rest);
            }
            for(size_t i=shell->tree.size();i-->0;)shell->refit(i);
        }
        std::vector<float> gain(cloth.size(),1.f);
        std::vector<P> start(cloth.size());
        bool clipped=false;
        for(size_t i=0;i<cloth.size();++i){
            auto base=add(cloth[i].rest,saved[i]);
            start[i]=point(blend[i],base);
            if(correction[i]==P{})continue;
            auto target=point(blend[i],add(base,correction[i]));
            for(auto shell:{&torso,&sleeves,&rollShell})if(!shell->tree.empty())
                gain[i]=std::min(gain[i],travelLimit(*shell,start[i],target,.0001f*scale));
            clipped|=gain[i]<1;
        }
        auto taper=[&]{
            for(int step=0;step<4;++step)for(auto [a,b]:edges){
                auto d=sub(cloth[a].rest,cloth[b].rest);
                float span2=std::max(dot(correction[a],correction[a]),dot(correction[b],correction[b]));
                float span=std::clamp(2*std::sqrt(span2),.024f*scale,.09f*scale);
                float slope=std::sqrt(dot(d,d))/span;
                gain[a]=std::min(gain[a],gain[b]+slope);
                gain[b]=std::min(gain[b],gain[a]+slope);
            }
        };
        if(clipped)taper();
        std::vector<P> next(cloth.size());
        for(int pass=0;pass<6;++pass){
            bool safe=true;
            auto trial=gain;
            for(int step=1;step<=steps;++step){
                auto backOff=[&](size_t i){
                    safe=false;
                    // Bisect the blocked interval and validate the whole
                    // surface again before accepting the shorter step.
                    float limit=pass<3?trial[i]*((step-.5f)/steps):0.f;
                    gain[i]=std::min(gain[i],limit);
                };
                for(size_t i=0;i<cloth.size();++i){
                    auto& v=cloth[i];P dir{};
                    offset[i]=add(saved[i],mul(correction[i],trial[i]*(float(step)/steps)));
                    next[i]=point(blend[i],add(v.rest,offset[i]));
                    if(next[i]==start[i])continue;
                    float allowed=contact(v.rest,start[i],dir);
                    if(contact(v.rest,next[i],dir)>allowed+.00001f*scale)backOff(i);
                }
                for(auto shell:{&torso,&sleeves,&rollShell})if(!shell->tree.empty()){
                    auto& x=shell->moved;
                    x=next;
                    for(auto& t:shell->locks){
                        if(x[t[0]]==start[t[0]]&&x[t[1]]==start[t[1]]&&x[t[2]]==start[t[2]])continue;
                        size_t face{},original{};float depth{},before{};
                        if(!shell->hit(0,t,shell->bounds(x,t),14,scale,&depth,&face))continue;
                        for(auto i:t)x[i]=start[i];
                        if(!shell->hit(0,t,shell->bounds(x,t),14,scale,&before,&original)||
                           original!=face||depth>before){
                            for(auto i:t)backOff(i);
                        }
                        for(auto i:t)x[i]=next[i];
                    }
                }
            }
            if(safe)return;
            taper();
        }
        offset.swap(saved);
    }
    void refreshShell(ExternalTorso& shell){
        if(shell.tree.empty())return;
        shell.skinShell(*this);
        for(size_t i=0;i<shell.moved.size();++i)
            shell.moved[i]=point(blend[i],add(cloth[i].rest,offset[i]));
    }
    // Intersections authored into the asset are not new contact impulses.
    // Revert a connected correction only when all its incident triangle
    // pairs have the same relative pose as at bind, and no arm presses it.
    void preserveRestPatches(){
        if(std::none_of(offset.begin(),offset.end(),[](P p){return p!=P{};}))return;
        std::vector<size_t> parent(offset.size());
        for(size_t i=0;i<parent.size();++i)parent[i]=i;
        auto root=[&](size_t i){
            while(i!=parent[i]){parent[i]=parent[parent[i]];i=parent[i];}
            return i;
        };
        for(auto [a,b]:edges)if(offset[a]!=P{}&&offset[b]!=P{})parent[root(b)]=root(a);
        std::vector<unsigned char> keep(parent.size());
        for(size_t i=0;i<parent.size();++i)if(initialDepth[i]>0)keep[root(i)]=1;
        for(auto h:{&torso,&sleeves,&rollShell})if(!h->tree.empty()){
            refreshShell(*h);
            for(auto& t:h->locks){
                size_t id=SIZE_MAX;
                for(auto i:t)if(offset[i]!=P{}){id=root(i);break;}
                if(id==SIZE_MAX||keep[id])continue;
                auto b=h->bounds(posed,t);
                for(size_t j=0;j<h->tree.size()&&!keep[id];){
                    auto& node=h->tree[j];
                    if(!b.overlaps(node.box)){j=node.past;continue;}
                    ++j;
                    if(node.left)continue;
                    for(size_t k=node.begin;k<node.end;++k){
                        if(!b.overlaps(h->shellBounds[k]))continue;
                        auto& f=h->shell[k];
                        if(!h->pierces(posed,t,h->points,f)&&!h->pierces(h->points,f,posed,t))continue;
                        auto moved=[&](P p,P rest){
                            auto d=sub(p,point(blend[t[0]],rest));
                            return dot(d,d)>4.e-12f*scale*scale;
                        };
                        for(auto i:t)if(moved(posed[i],cloth[i].rest))keep[id]=1;
                        for(auto i:f)if(moved(h->points[i],h->samples[i].rest))keep[id]=1;
                    }
                }
            }
        }
        for(size_t i=0;i<offset.size();++i)if(!keep[root(i)])offset[i]={};
    }
    // Trim only the excess of a solved PMX contact patch. Native Swing and
    // the underlying skin remain fixed. This is a stateless solution.
    void easeContact(){
        if(!sourceContact||torso.locks.empty()||!yawMass.empty())return;
        std::vector<size_t> active;
        for(size_t i=0;i<offset.size();++i)if(offset[i]!=P{})active.push_back(i);
        if(active.empty())return;
        auto surfaces={&torso,&sleeves,&rollShell};
        refreshShell(trimGuard);
        std::vector<float> gain(offset.size());
        std::vector<P> delta(offset.size());
        auto original=posed;
        std::vector<size_t> faces;
        std::vector<unsigned char> marked(torso.locks.size());
        for(auto i:active){
            auto a=original[i]=point(blend[i],add(cloth[i].rest,offset[i]));
            auto d=delta[i]=sub(a,posed[i]);
            float g=1;
            // Keep the original depth clearance along the arm normal.
            for(auto& arm:arms){
                auto r=sub(a,closest(a,point(skin[arm.a],arm.start),point(skin[arm.b],arm.end)));
                float c=dot(d,r);
                if(c<=0)continue;
                float length=std::sqrt(dot(r,r));
                g=std::min(g,std::max(0.f,length-arm.radius)*length/c);
            }
            for(auto h:surfaces)if(!h->tree.empty())
                g=std::min(g,travelLimit(*h,a,posed[i],.0003f*scale));
            gain[i]=g;
            for(size_t j:torso.adjacent[i])if(!marked[j]){marked[j]=1;faces.push_back(j);}
        }
        // Equal gain interpolates both endpoints toward the authored edge.
        // Bound unequal gain by solving the edge-length and relative motion
        // quadratics. Only the endpoint released farther may be backed off.
        auto taper=[&]{
            for(int k=0;k<2;++k)for(auto f:faces){
                auto& t=torso.locks[f];
                for(int j=0;j<3;++j){
                    size_t a=t[j],b=t[(j+1)%3];
                    if(gain[a]<gain[b])std::swap(a,b);
                    if(gain[a]<=gain[b])continue;
                    auto edge=sub(posed[a],posed[b]),diff=sub(delta[a],delta[b]);
                    auto old=add(edge,diff),base=add(edge,mul(diff,1-gain[b]));
                    float limit=std::max(dot(old,old),dot(edge,edge));
                    auto d=delta[a];
                    float aa=dot(d,d);
                    auto cap=[&](P start,float bound){
                        float b0=dot(d,start),c=std::min(0.f,dot(start,start)-bound);
                        float x=gain[a]-gain[b];
                        if(x*(x*aa-2*b0)+c>0&&aa>1.e-12f)
                            gain[a]=gain[b]+.995f*std::max(0.f,(b0+std::sqrt(std::max(0.f,b0*b0-aa*c)))/aa);
                    };
                    cap(base,limit);
                    cap(mul(diff,1-gain[b]),dot(diff,diff)+.0004f*.0004f*scale*scale);
                }
            }
        };
        taper();
        std::vector<P> trial=posed;
        for(int pass=0;pass<8;++pass){
            for(auto i:active)
                trial[i]=point(blend[i],add(cloth[i].rest,mul(offset[i],1-gain[i])));
            bool safe=true;
            if(!trimGuard.tree.empty()){
                trimGuard.moved=trial;
                for(auto f:faces){
                    auto& t=torso.locks[f];
                    if(gain[t[0]]+gain[t[1]]+gain[t[2]]==0)continue;
                    size_t first{},prior{};
                    float span{},before{};
                    if(trimGuard.hit(0,t,trimGuard.bounds(trial,t),14,scale,&span,&first)){
                        for(auto i:t)trimGuard.moved[i]=original[i];
                        bool same=trimGuard.hit(0,t,trimGuard.bounds(original,t),14,scale,&before,&prior);
                        for(auto i:t)trimGuard.moved[i]=trial[i];
                        if(same&&first==prior&&span<=before)continue;
                        for(auto i:t)gain[i]*=pass<2?.5f:0.f;
                        safe=false;
                    }
                }
            }
            for(auto f:faces){
                auto t=torso.locks[f];
                auto normal=[&](P a,P b,P c){return cross(sub(b,a),sub(c,a));};
                auto p=[&](size_t i){return add(posed[i],delta[i]);};
                auto n=normal(posed[t[0]],posed[t[1]],posed[t[2]]);
                auto next=normal(trial[t[0]],trial[t[1]],trial[t[2]]);
                if(dot(n,next)<0&&dot(n,normal(p(t[0]),p(t[1]),p(t[2])))>=0){
                    for(auto i:t)gain[i]=0;
                    safe=false;
                }
            }
            for(auto h:surfaces)if(!h->tree.empty()){
                h->moved=trial;
                for(auto f:faces){
                    auto& t=torso.locks[f];
                    if(gain[t[0]]+gain[t[1]]+gain[t[2]]==0)continue;
                    if(!h->hit(0,t,h->bounds(h->moved,t),14,scale))continue;
                    safe=false;
                    for(auto i:t)gain[i]*=pass<4?.5f:0.f;
                }
            }
            if(safe){
                // Local caps are iterative. Reject a non-converged patch
                // instead of introducing a new peak or a sharper crease.
                float before=0,after=0;
                double oldSlope=0,newSlope=0;
                for(auto f:faces){
                    auto t=torso.locks[f];
                    for(int k=0;k<3;++k){
                        auto a=t[k],b=t[(k+1)%3];
                        auto rest=sub(posed[a],posed[b]);
                        float length=std::sqrt(dot(rest,rest));
                        auto u=sub(original[a],original[b]),v=sub(trial[a],trial[b]);
                        before=std::max(before,std::sqrt(dot(u,u))-length);
                        after=std::max(after,std::sqrt(dot(v,v))-length);
                        auto du=sub(u,rest),dv=sub(v,rest);
                        oldSlope+=dot(du,du);newSlope+=dot(dv,dv);
                    }
                }
                if(after>before||newSlope>oldSlope)break;
                for(auto i:active)offset[i]=mul(offset[i],1-gain[i]);
                return;
            }
            taper();
        }
        for(auto h:surfaces)if(!h->tree.empty())h->moved=original;
    }

    // A dense lock can catch the lip of a collar. Three topological rings
    // then move only a few millimetres, leaving the transition in the cloth.
    // Retry only a verified residual without concurrent sleeve contacts.
    // Use the receiver's moving frame and a physical falloff from the patch.
    template<class Project>
    void releaseCollar(size_t previous,bool checkedSleeve,Project project){
        auto& t=torso;
        const auto count=t.remainingHits-previous;
        if(!count||count>64||t.tree.empty()||t.crossings(*this,scale)!=count)return;
        constexpr int span=18;
        std::vector<unsigned char> ring(cloth.size(),span),seen(t.locks.size());
        std::vector<size_t> patch,faces;
        auto& initial=t.moved;
        M carrier{};
        for(size_t j=0;j<t.locks.size();++j)if(t.hits[j]){
            auto& f=t.locks[j];
            auto k=t.firstHit(0,f,t.bounds(initial,f),initial);
            if(k==SIZE_MAX)return;
            auto m=matrix(t.samples[t.shell[k][0]].w);
            for(size_t z=0;z<16;z++)carrier[z]+=m[z]/float(count);
            for(auto i:f)if(ring[i]){patch.push_back(i);ring[i]=0;}
            seen[j]=1;faces.push_back(j);
        }
        if(patch.empty())return;
        P middle{},rest{};
        for(auto i:patch){middle=add(middle,posed[i]);rest=add(rest,cloth[i].rest);}
        middle=mul(middle,1.f/patch.size());
        // Disconnected contacts outside the falloff cannot be treated as
        // a single translation. Leave them to the existing island solver.
        for(auto i:patch){
            auto d=sub(posed[i],middle);
            if(dot(d,d)>.055f*.055f*scale*scale)return;
        }
        const float radius=.08f*scale;
        for(size_t j=0;j<patch.size();++j){
            auto i=patch[j];
            for(auto f:t.adjacent[i]){
                if(!seen[f]){seen[f]=1;faces.push_back(f);}
                if(ring[i]+1<span)for(auto v:t.locks[f])if(ring[v]==span){
                    auto d=sub(posed[v],middle);
                    if(dot(d,d)<radius*radius){ring[v]=ring[i]+1;patch.push_back(v);}
                }
            }
            if(faces.size()>1536||patch.size()>768)return;
        }
        // Include edges and faces on the transition to unmoved hair.
        struct Edge {size_t a,b;float len,cap;};
        auto mag=[](P a){return std::sqrt(dot(a,a));};
        std::vector<Edge> links;
        for(auto [a,b]:edges)if(ring[a]<span||ring[b]<span){
            float len=mag(sub(posed[a],posed[b]));
            links.push_back({a,b,len,std::max(len*1.09f+.0004f*scale,mag(sub(initial[a],initial[b])))});
        }
        struct Quality {size_t flips{},stretch{};float excess{};};
        auto quality=[&](const auto& x){
            Quality q;
            for(auto f:faces){
                auto [a,b,c]=t.locks[f];
                auto normal=[&](const auto& p){return cross(sub(p[b],p[a]),sub(p[c],p[a]));};
                auto n=normal(posed);q.flips+=dot(n,n)>1.e-12f&&dot(n,normal(x))<0;
            }
            for(auto [a,b,len,cap]:links){
                auto now=mag(sub(x[a],x[b]));
                q.excess=std::max(q.excess,now-len);
                q.stretch+=len>=.010f&&now>len*1.2f;
            }
            return q;
        };
        if(!checkedSleeve&&!sleeves.tree.empty())sleeves.skinShell(*this);
        auto before=quality(initial);
        std::vector<float> gain(cloth.size());
        for(auto i:patch)gain[i]=std::clamp((.055f*scale-mag(sub(posed[i],middle)))/(.040f*scale),0.f,1.f);
        auto up=col(carrier,4),front=col(carrier,8);
        auto side=mul(col(carrier,0),rest[0]<0?-1.f:1.f);
        // Preserve the current solution outside the trapped patch. Search
        // locally in receiver space, starting with the shortest translations.
        const auto diagonal=add(up,front);
        const P axes[]{side,add(side,front),sub(side,front),diagonal,mul(diagonal,-1),
                       add(side,up),sub(side,up),add(side,diagonal),sub(side,diagonal),
                       sub(diagonal,side),add(side,sub(up,front)),add(side,sub(front,up))};
        constexpr float steps[]{.004f,.008f,.014f,.022f,.032f};
        constexpr size_t end=std::size(steps)*std::size(axes);
        struct Lane {std::vector<P> pose,offsets;};
        std::array<Lane,ContactSearch::width> lanes;
        for(auto& lane:lanes){lane.pose=initial;lane.offsets=offset;}
        auto test=[&](size_t lane,size_t k,size_t) noexcept->size_t{
            auto& x=lanes[lane].pose;
            auto& candidate=lanes[lane].offsets;
            auto d=steps[k/std::size(axes)];auto axis=axes[k%std::size(axes)];
            auto delta=mul(unit(axis),d*scale);
            for(auto i:patch){
                auto wanted=add(initial[i],delta);
                x[i]=add(initial[i],mul(sub(wanted,initial[i]),gain[i]));
            }
            // A trial must clear the whole collar before we spend time
            // projecting the arm constraints and relaxing its edge lengths.
            // These provisional positions never become the accepted pose.
            for(auto f:faces){
                auto& a=t.locks[f];
                if(t.firstHit(0,a,t.bounds(x,a),x)!=SIZE_MAX)return 1;
            }
            auto constrain=[&]{
                for(auto i:patch){
                    candidate[i]=offset[i];
                    x[i]=project.trial(i,sub(x[i],initial[i]),candidate[i]);
                }
            };
            constrain();
            for(int pass=0;pass<(d<.025f?4:6);++pass){
                for(auto [a,b,len,cap]:links){
                    auto v=sub(x[a],x[b]);auto l=mag(v);
                    if(l<=cap)continue;
                    auto diff=mul(v,1.f-cap/l);
                    if(ring[a]<span)x[a]=sub(x[a],mul(diff,ring[b]<span?.5f:1.f));
                    if(ring[b]<span)x[b]=add(x[b],mul(diff,ring[a]<span?.5f:1.f));
                }
            }
            constrain();
            for(size_t j=0;j<count;++j){
                auto& f=t.locks[faces[j]];
                if(t.firstHit(0,f,t.bounds(x,f),x)!=SIZE_MAX)return 1;
            }
            auto q=quality(x);
            if(q.flips>before.flips&&q.stretch<=before.stretch&&q.excess<=before.excess){
                for(auto f:faces){
                    auto [a,b,c]=t.locks[f];
                    auto normal=[&](const auto& p){return cross(sub(p[b],p[a]),sub(p[c],p[a]));};
                    auto n=normal(posed);float size=dot(n,n);
                    if(size<=1.e-12f||dot(n,normal(initial))<0)continue;
                    float amount=.1f*size-dot(n,normal(x));
                    if(amount<=0)continue;
                    P g[]{cross(sub(x[b],x[c]),n),cross(sub(x[c],x[a]),n),cross(sub(x[a],x[b]),n)};
                    float sum=0;
                    for(int j=0;j<3;j++)if(ring[t.locks[f][j]]<span)sum+=dot(g[j],g[j]);
                    if(sum>1.e-20f)for(int j=0;j<3;j++){
                        auto i=t.locks[f][j];
                        if(ring[i]<span)x[i]=add(x[i],mul(g[j],amount/sum));
                    }
                }
                constrain();q=quality(x);
            }
            if(q.flips>before.flips||q.stretch>before.stretch||q.excess>before.excess)return 1;
            for(auto f:faces){
                auto& a=t.locks[f];auto box=t.bounds(x,a);
                auto hit=[&](const auto& s){return !s.tree.empty()&&s.firstHit(0,a,box,x)!=SIZE_MAX;};
                if(hit(t)||hit(sleeves)||hit(rollShell))return 1;
            }
            return 0;
        };
        auto best=ContactSearch::choose(lanes.size(),0,end,1,true,test);
        if(best.index==end)return;
        auto& x=lanes[best.lane].pose;
        auto& candidate=lanes[best.lane].offsets;
        // Pull the candidate back toward the incoming pose. On a
        // recontact, hold only the obstructed vertices. Limit the
        // gradient across the transition, then validate the whole patch.
        auto full=candidate;
        auto safe=x;
        for(auto i:patch)gain[i]=.85f;
        for(int pass=0;pass<5;++pass){
            for(int sweep=0;sweep<2;++sweep)for(auto [a,b,len,cap]:links){
                if(gain[b]>gain[a])std::swap(a,b);
                if(gain[a]<=gain[b])continue;
                float dist=mag(sub(x[a],initial[a]));
                if(dist>1.e-6f)gain[a]=std::min(gain[a],gain[b]+(.2f*len+.0003f*scale)/dist);
            }
            for(auto i:patch){
                candidate[i]=full[i];safe[i]=x[i];
                if(gain[i]>0)safe[i]=project.trial(i,mul(sub(initial[i],x[i]),gain[i]),candidate[i]);
            }
            bool clean=true;
            for(auto f:faces){
                auto& a=t.locks[f];auto box=t.bounds(safe,a);
                auto hit=[&](const auto& s){return !s.tree.empty()&&s.firstHit(0,a,box,safe)!=SIZE_MAX;};
                if(hit(t)||hit(sleeves)||hit(rollShell)){
                    clean=false;
                    for(auto i:a)gain[i]*=pass<2?.5f:0.f;
                }
            }
            if(!clean)continue;
            auto fresh=quality(safe);
            if(fresh.flips<=before.flips&&fresh.stretch<=before.stretch&&fresh.excess<=before.excess){
                full=candidate;x.swap(safe);
            }
            break;
        }
        candidate.swap(full);
        for(auto i:patch)offset[i]=candidate[i];
        t.remainingHits=previous;
        t.moved=t.tested=std::move(x);
        t.hits.assign(t.locks.size(),0);
    }
    // Store only solver offsets and the last sampled pose. A static replay,
    // PMX source dynamics and a newly visible actor never inherit a correction.
    bool followContactPose{},hadSleeve{};
    std::vector<P> priorOffsets,priorPoints;
    std::vector<M> priorSkin;
    void resetHistory(){
        ExternalCloth::resetHistory();
        priorOffsets.clear();priorPoints.clear();priorSkin.clear();slip.clear();hadSleeve=false;
    }
    // Project the actual upper garment along an oblique up/forward direction.
    // It supplies a consistent exit side to the exact contact pass when
    // a front lock is squeezed between a collar and a turning head.
    int shoulderGuide=-1;
    std::vector<size_t> shoulderLocks,shoulderPoints;
    template<class Project> void guideShoulder(Project project){
        if(shoulderGuide<0||shoulderLocks.empty()||shoulderPoints.empty())return;
        auto& m=skin[shoulderGuide];
        auto side=unit(col(m,0)),up=unit(col(m,4)),front=unit(col(m,8));
        auto origin=point(m,{0,shoulder,0});
        auto axis=unit(add(mul(front,.8f),mul(up,1.5f))),slope=unit(cross(axis,side));
        constexpr int n=80;
        float gap=.005f*scale,step=gap*1.1f;
        std::array<float,n*n> body;body.fill(-1.f);
        auto coordinate=[&](P d,P t){return dot(d,t)/gap+n/2;};
        for(auto j:shoulderPoints){
            auto& v=torso.samples[j];
            auto d=sub(point(matrix(v.w),v.rest),origin);
            int x=int(coordinate(d,side)+.5f),y=int(coordinate(d,slope)+.5f);
            if(x<0||y<0||x>=n||y>=n)continue;
            body[x+n*y]=std::max(body[x+n*y],dot(d,axis));
        }
        for(int y=1;y<n-1;++y)for(int x=1;x<n-1;++x){
            int i=y*n+x;
            body[i]=std::max({body[i],std::max(body[i-1],body[i-n])-step,std::max(body[i-n-1],body[i-n+1])-1.4142f*step});
        }
        for(int y=n-2;y>=1;--y)for(int x=n-2;x>=1;--x){
            int i=y*n+x;
            body[i]=std::max({body[i],std::max(body[i+1],body[i+n])-step,std::max(body[i+n+1],body[i+n-1])-1.4142f*step});
        }
        std::vector<float> amount(cloth.size());
        float peakGap=0;
        // The seed fades behind the shoulder and along the lock.
        constexpr float back=.025f,fade=.017f,pad=.002f,falloff=.20f;
        for(size_t i:shoulderLocks){
            auto d=sub(posed[i],origin);
            float u=coordinate(d,side),v=coordinate(d,slope);
            if(!(u>=1&&u<n-2&&v>=1&&v<n-2))continue;
            auto a=body.data()+int(u)+int(v)*n;
            float x=u-int(u),y=v-int(v);
            float bound=std::lerp(std::lerp(a[0],a[1],x),std::lerp(a[n],a[n+1],x),y);
            float penetration=bound-dot(d,axis)+pad*scale;
            if(penetration<=0)continue;
            float z=std::min(cloth[i].rest[2],dot(d,front));
            float taper=std::clamp((z+back*scale)/(fade*scale),0.f,1.f);
            amount[i]=std::min(.043f*scale,penetration)*taper;
            peakGap=std::max(peakGap,amount[i]);
        }
        if(peakGap<.001f*scale)return;
        for(int pass=0;pass<4;++pass)for(auto [i,j]:edges){
            if(amount[i]==amount[j])continue;
            auto e=sub(posed[i],posed[j]);
            float weight=falloff*std::sqrt(dot(e,e))+.00018f*scale;
            amount[i]=std::max(amount[i],amount[j]-weight);
            amount[j]=std::max(amount[j],amount[i]-weight);
        }
        for(size_t i=0;i<amount.size();i++)if(amount[i]>.0002f*scale){
            auto p=point(blend[i],add(cloth[i].rest,offset[i]));
            auto goal=add(posed[i],mul(axis,amount[i]));float diff=dot(sub(goal,p),axis);
            if(diff>0)project(i,mul(axis,diff));
        }
    }
    // A failed escape weakens only its connected neighbourhood on the
    // next moving pose. A saturated prior cannot keep pressing into an arm.
    std::vector<float> slip;
    // At a confirmed crossing, search in the local hair frame. Only the
    // verified thick-sleeve patch may travel beyond the ordinary limit.
    // The taper follows mesh geodesics, never a nearby disconnected lock.
    template<class Project> void freeSleeve(size_t mainStart,size_t rollStart,bool checked,Project project,size_t tip=SIZE_MAX){
        const bool tension=tip!=SIZE_MAX;
        auto main=sleeves.remainingHits-mainStart,roll=rollShell.remainingHits-rollStart;
        if(main+roll>128||torso.tree.empty())return;
        if(!checked&&!sleeves.tree.empty())sleeves.skinShell(*this);
        auto count=[&](auto& t){return t.tree.empty()?size_t{}:t.crossings(*this,scale);};
        auto a=count(sleeves),b=count(rollShell);
        if(a!=main||b!=roll)return;
        auto& t=torso;
        auto mag=[](P v){return std::sqrt(dot(v,v));};
        auto initial=(b?rollShell:sleeves).moved;
        std::vector<unsigned char> hot(cloth.size());
        for(size_t f=0;f<t.locks.size();++f)if((a&&sleeves.hits[f])||(b&&rollShell.hits[f]))
            for(auto i:t.locks[f])hot[i]=1;
        std::vector<size_t> core,patch,affected;
        std::vector<float> weight(cloth.size());
        auto x=initial,candidate=offset;
        if(tension)hot[tip]=1;
        unsigned groups=0;
        for(size_t root=0;root<hot.size();++root)if(hot[root]){
            if(++groups>4)break;
            core.clear();patch.clear();affected.clear();
            P up{},front{},rest{};
            for(size_t j=0;j<hot.size();++j)if(hot[j]&&mag(sub(posed[root],posed[j]))<.17f*scale){
                core.push_back(j);hot[j]=0;
                up=add(up,col(blend[j],4));front=add(front,col(blend[j],8));
                rest=add(rest,cloth[j].rest);
            }
            rest=mul(rest,1.f/core.size());up=unit(up);front=unit(front);
            if(rest[1]>shoulder+.16f*scale)continue;
            auto side=unit(cross(up,front));if(rest[0]<0)side=mul(side,-1);
            std::fill(weight.begin(),weight.end(),0.f);
            float radius=.225f*scale;
            std::vector<std::pair<float,size_t>> queue;
            for(auto i:core){weight[i]=1.10f;queue.emplace_back(weight[i],i);}
            std::make_heap(queue.begin(),queue.end());
            while(!queue.empty()){
                std::pop_heap(queue.begin(),queue.end());
                auto [amount,i]=queue.back();queue.pop_back();
                if(amount<weight[i])continue;
                for(auto f:t.adjacent[i])for(auto j:t.locks[f]){
                    if(weight[j]>=amount)continue;
                    float updated=amount-mag(sub(posed[i],posed[j]))/radius;
                    if(updated<=weight[j])continue;
                    weight[j]=updated;queue.emplace_back(updated,j);std::push_heap(queue.begin(),queue.end());
                }
            }
            for(size_t i=0;i<weight.size();i++)if(weight[i]>0){
                weight[i]=std::min(weight[i],std::clamp((shoulder+.275f*scale-cloth[i].rest[1])/(.11f*scale),0.f,1.f));
                if(weight[i]>0)patch.push_back(i);
            }
            if(patch.size()>1700)continue;
            int startMain=0,startRoll=0;
            struct Link {size_t u,v;float len,cap;};
            std::vector<Link> links;
            for(auto [u,v]:edges)if(weight[u]+weight[v]>0){
                auto len=mag(sub(posed[u],posed[v]));links.push_back({u,v,len,len+std::min(.067f*len+.00025f*scale,.00185f*scale)});
            }
            for(size_t f=0;f<t.locks.size();f++){
                auto [u,v,w]=t.locks[f];if(weight[u]+weight[v]+weight[w]<=0)continue;
                affected.push_back(f);
                if((a&&sleeves.hits[f])||(b&&rollShell.hits[f])){
                    std::swap(affected[startMain+startRoll],affected.back());
                    if(a&&sleeves.hits[f])++startMain;else ++startRoll;
                }
            }
            if(!startMain&&!startRoll&&!tension)continue;
            auto blocked=[&](size_t f){
                auto& tri=t.locks[f];auto box=t.bounds(x,tri);
                auto hit=[&](auto& h){return !h.tree.empty()&&h.firstHit(0,tri,box,x)!=SIZE_MAX;};
                return hit(sleeves)||hit(rollShell)||hit(t);
            };
            struct Penalty{int flips{},longer{};float maximum{},ratio{};};
            auto quality=[&]{
                Penalty q;
                for(auto f:affected){
                    auto [i,j,k]=t.locks[f];
                    auto n=[&](auto& y){return cross(sub(y[j],y[i]),sub(y[k],y[i]));};
                    auto normal=n(posed);
                    q.flips+=dot(normal,normal)>1.e-12f&&dot(normal,n(x))<0;
                }
                for(auto& [u,v,len,cap]:links){
                    float size=mag(sub(x[u],x[v]));q.maximum=std::max(q.maximum,size-len);
                    if(len>=.01f){q.longer+=size>1.2f*len;q.ratio=std::max(q.ratio,size/len);}
                }
                return q;
            };
            auto before=quality();
            int attempts=0,strict=0;bool accepted=false;
            bool memory=priorOffsets.size()==offset.size();
            float budget=0;
            P outward{};
            for(auto i:patch)if(memory){
                auto size=mag(sub(priorOffsets[i],offset[i]));
                budget=std::max({budget,size,.019f*scale+mag(sub(priorPoints[i],posed[i]))});
                outward=add(outward,mul(sub(point(blend[i],add(cloth[i].rest,priorOffsets[i])),posed[i]),weight[i]));
            }
            float grace=.044f,hard=.064f;
            budget=std::min(std::max(budget,grace*scale),hard*scale);
            size_t best=SIZE_MAX;
            auto pending=offset;
            float facing=rest[2]<0?-1.f:1.f;
            const P axes[]={unit(outward),add(mul(side,-1),mul(front,2*facing)),add(mul(side,-2),mul(front,2*facing)),
                mul(front,facing),add(mul(side,-2),mul(front,facing)),add(mul(side,-2),up),
                add(mul(side,-2),mul(up,-1)),add(add(mul(side,-2),up),mul(front,2*facing)),
                add(add(mul(side,-2),mul(up,-1)),mul(front,2*facing)),
                add(add(mul(side,-1),up),mul(front,2*facing)),add(add(mul(side,-1),mul(up,-1)),mul(front,2*facing)),
                add(side,mul(front,2*facing)),add(mul(side,2),mul(front,2*facing)),
                add(mul(side,2),mul(front,facing)),side,mul(side,-1),add(mul(side,2),up),add(mul(side,2),mul(up,-1)),
                mul(front,-facing),add(mul(side,-2),mul(front,-2*facing)),add(mul(side,2),mul(front,-2*facing))};
            // Order likely blockers first. Never run more than four full
            // constraint sweeps per island, even on pathological sleeves.
            std::vector<int> stamp(cloth.size());
            for(float d:{.0f,.024f,.036f,.044f,.056f,.068f,.074f}){
                for(auto axis:axes){
                    if(memory&&dot(axis,axis)<.0001f)continue;
                    if(strict>=4)break;
                    if(!d&&attempts)break;
                    auto delta=mul(unit(axis),d*scale);

                    ++attempts;
                    bool clear=true;
                    for(size_t j=0;j<affected.size();j++){
                        for(auto i:t.locks[affected[j]])if(stamp[i]!=attempts&&weight[i]>0){
                            stamp[i]=attempts;
                            x[i]=add(initial[i],mul(sub(add(posed[i],delta),initial[i]),weight[i]));
                        }
                        if(!blocked(affected[j]))continue;
                        std::swap(affected[0],affected[j]);clear=false;break;
                    }
                    if(!clear)continue;
                    ++strict;
                    // Alternate strain relaxation with the existing arm projection.
                    for(int pass=0;pass<16;pass++){
                        for(auto [u,v,len,cap]:links){
                            auto r=sub(x[u],x[v]);auto m2=dot(r,r);if(m2<=cap*cap)continue;
                            auto step=mul(r,1-cap/std::sqrt(m2));
                            float a=weight[u]?(weight[v]?(.5f+.45f*(weight[v]-weight[u])):1.f):0.f;
                            x[u]=sub(x[u],mul(step,a));x[v]=add(x[v],mul(step,1-a));
                        }
                        if(pass%4!=3)continue;
                        for(auto i:patch){
                            candidate[i]=offset[i];
                            x[i]=project.trial(i,sub(x[i],initial[i]),candidate[i]);
                        }
                    }
                    auto after=quality();
                    bool fit=after.flips<=before.flips&&after.longer<=before.longer&&after.maximum<=std::max(.003f*scale,before.maximum)&&
                             after.ratio<=std::max(1.2f,before.ratio);
                    for(auto f:affected)if(blocked(f)){clear=false;break;}
                    if(!clear||!fit||(tension&&after.maximum>=.8f*before.maximum))continue;
                    if(memory){
                        float travel=0;for(auto i:patch)travel=std::max(travel,mag(sub(candidate[i],priorOffsets[i])));
                        if(travel>budget+.0001f*scale){
                            // A full escape across the arm can itself be a pop.
                            // Recheck all three shells after limiting its travel.
                            if(tension)continue;
                            float step=budget/travel;
                            for(auto i:patch){
                                auto q=add(priorOffsets[i],mul(sub(candidate[i],priorOffsets[i]),step));
                                auto goal=point(blend[i],add(cloth[i].rest,q));candidate[i]=offset[i];
                                x[i]=project.trial(i,sub(goal,initial[i]),candidate[i]);
                            }
                            auto fade=quality();
                            if(fade.flips>before.flips||fade.longer>before.longer||
                                fade.maximum>std::max(.003f*scale,before.maximum)||fade.ratio>std::max(1.2f,before.ratio))continue;
                            int arm=0,helper=0;bool free=true;
                            for(auto f:affected){
                                auto& tri=t.locks[f];auto box=t.bounds(x,tri);
                                auto hit=[&](auto& h){return !h.tree.empty()&&h.firstHit(0,tri,box,x)!=SIZE_MAX;};
                                arm+=hit(sleeves);helper+=hit(rollShell);
                                if(hit(t)||arm>startMain||helper>startRoll||arm+helper>=startMain+startRoll){free=false;break;}
                            }
                            if(!free)continue;
                            if(arm+helper>0){
                                if(size_t(arm+helper)<best){
                                    best=arm+helper;
                                    for(auto i:patch)pending[i]=candidate[i];
                                }
                                continue;
                            }
                        }
                    }
                    for(auto i:patch)offset[i]=candidate[i];
                    accepted=true;break;
                }
                if(accepted||strict>=4)break;
            }
            if(!accepted&&best!=SIZE_MAX){
                for(auto i:patch){
                    offset[i]=pending[i];
                    x[i]=point(blend[i],add(cloth[i].rest,offset[i]));
                }
                accepted=true;
            }
            if(accepted){
                if(!tension&&!slip.empty())for(auto i:patch)slip[i]=0;
                a=count(sleeves);b=count(rollShell);
                sleeves.remainingHits=mainStart+a;rollShell.remainingHits=rollStart+b;initial=x;
                if(!a&&!b)break;
            }else{
                if(tension)return;
                if(slip.empty())slip.resize(cloth.size());
                for(auto i:patch){
                    x[i]=initial[i];
                    slip[i]=std::max(slip[i],weight[i]);
                }
            }
        }
    }
    // Do not feed this last contour repair back into the predictor. Moving
    // one tip can otherwise alternate the contact side from sample to sample.
    template<class Project> void relaxOvershoot(Project project,bool checked){
        if(torso.tree.empty())return;
        bool ready=false;
        std::vector<P> x;
        int budget=64;
        for(int pass=0;pass<3;++pass){
            bool improved=false;
            for(auto [i,j]:edges){
                if(offset[i]==offset[j])continue;
                auto p=ready?x[i]:point(blend[i],add(cloth[i].rest,offset[i]));
                auto q=ready?x[j]:point(blend[j],add(cloth[j].rest,offset[j]));
                auto e=sub(posed[i],posed[j]);float len=std::sqrt(dot(e,e));
                auto d=sub(p,q);
                float onset=len+std::min(.012f*scale,.25f*len+.003f*scale);
                if(dot(d,d)<=onset*onset)continue;
                if(!ready){
                    if(!checked&&!sleeves.tree.empty())sleeves.skinShell(*this);
                    x.resize(offset.size());
                    for(size_t k=0;k<offset.size();k++)x[k]=point(blend[k],add(cloth[k].rest,offset[k]));
                    ready=true;
                }
                if(dot(offset[i],offset[i])<dot(offset[j],offset[j]))std::swap(i,j);
                float limit=1.13f*len+.0005f*scale;
                for(auto u:{i,j}){
                    auto v=i==u?j:i;
                    auto move=sub(x[v],x[u]);float length=std::sqrt(dot(move,move));
                    if(length<=limit)break;
                    for(float fraction:{1.f,.5f,.25f}){
                        if(!budget--)return;
                        auto before=x[u],candidate=offset[u];
                        x[u]=project.trial(u,mul(move,fraction*(1-limit/length)),candidate);
                        auto r=sub(x[v],x[u]);bool ok=dot(r,r)<length*length;
                        for(auto f:torso.adjacent[u]){
                            if(!ok)break;
                            auto& tri=torso.locks[f];
                            auto box=torso.bounds(x,tri);
                            auto blocked=[&](auto& h){
                                return !h.tree.empty()&&h.firstHit(0,tri,box,x)!=SIZE_MAX;
                            };
                            if(blocked(torso)||blocked(sleeves)||blocked(rollShell)){ok=false;break;}
                            auto trial=x[u];x[u]=before;box=torso.bounds(x,tri);
                            bool crossed=blocked(torso)||blocked(sleeves)||blocked(rollShell);
                            x[u]=trial;
                            if(crossed){ok=false;break;}
                            auto a=tri[0]==u?tri[1]:tri[0],b=tri[2]==u?tri[1]:tri[2];
                            auto normal=cross(sub(posed[a],posed[u]),sub(posed[b],posed[u]));
                            auto sign=[&](P origin){return dot(normal,cross(sub(x[a],origin),sub(x[b],origin)));};
                            if(sign(x[u])<0&&sign(before)>=0){ok=false;break;}
                            for(auto k:{a,b}){
                                auto base=sub(posed[k],posed[u]),old=sub(x[k],before),now=sub(x[k],x[u]);
                                float cap=1.17f*std::sqrt(dot(base,base))+.0002f*scale;
                                if(dot(now,now)>std::max(dot(old,old),cap*cap)){ok=false;break;}
                            }
                        }
                        if(ok){offset[u]=candidate;improved=true;break;}
                        x[u]=before;
                    }
                }
            }
            if(!improved)break;
        }
    }
    // A collision-free endpoint may jump across a whole shoulder or sleeve.
    // Limit the displayed correction only, never the next solver prediction.
    template<class Project> void easeStep(const std::vector<P>& drawn,const std::vector<P>& raw, bool checked,Project project){
        if(drawn.size()!=cloth.size()||raw.size()!=cloth.size()||torso.locks.empty())return;
        auto mag=[](P v){return std::sqrt(dot(v,v));};
        // Avoid touching the receiver trees on native-sized motion.
        bool fast=false;
        for(size_t i=0;i<offset.size();++i){
            auto d=sub(offset[i],drawn[i]);
            if(dot(d,d)>.000121f*scale*scale&&mag(d)>.011f*scale+.22f*mag(sub(posed[i],raw[i]))){fast=true;break;}
        }
        if(!fast)return;
        std::vector<size_t> active;
        std::vector<float> weight;
        for(size_t i=0;i<offset.size();++i){
            auto d=sub(offset[i],drawn[i]);
            if(dot(d,d)<=.000025f*scale*scale)continue;
            float travel=mag(d),limit=.004f*scale+.29f*mag(sub(posed[i],raw[i]));
            if(travel<=limit)continue;
            if(active.empty())weight.resize(offset.size());
            active.push_back(i);weight[i]=std::min(.83f,1-limit/travel);
        }
        if(active.empty())return;
        if(!checked&&!sleeves.tree.empty())sleeves.skinShell(*this);
        auto& t=torso;
        auto goal=offset;
        std::vector<P> current(cloth.size());
        for(size_t i=0;i<offset.size();++i)current[i]=point(blend[i],add(cloth[i].rest,offset[i]));
        auto x=current;
        std::vector<size_t> faces;
        for(size_t i=0;i<t.locks.size();++i){
            auto [a,b,c]=t.locks[i];if(weight[a]+weight[b]+weight[c]>0)faces.push_back(i);
        }
        struct Limit{size_t a,b;float cap,initial;};
        std::vector<Limit> limits;
        float high=.003f*scale;
        for(auto [i,j]:edges)if(weight[i]+weight[j]>0){
            float len=mag(sub(posed[i],posed[j]));
            auto size=mag(sub(current[i],current[j]));
            high=std::max(high,size-len);
            limits.push_back({i,j,len,size});
        }
        for(auto& [i,j,len,size]:limits)len=std::max(size,len+std::min(high,.18f*len+.0001f*scale));
        auto factor=weight;
        std::vector<unsigned char> changed(cloth.size());
        for(int pass=0;pass<10;++pass){
            bool again=false;
            for(auto i:active){
                if(pass&&factor[i]==weight[i])continue;
                changed[i]=pass;weight[i]=factor[i];x[i]=current[i];goal[i]=offset[i];
                if(!weight[i])continue;
                auto delta=mul(sub(drawn[i],offset[i]),weight[i]);
                auto p=point(blend[i],add(cloth[i].rest,add(offset[i],delta)));
                x[i]=project.trial(i,sub(p,current[i]),goal[i]);
                if(mag(sub(goal[i],drawn[i]))>=mag(sub(offset[i],drawn[i]))){
                    x[i]=current[i];factor[i]=weight[i]=0;
                }
            }
            for(auto f:faces){
                auto& tri=t.locks[f];auto [i,j,k]=tri;
                if(changed[i]!=pass&&changed[j]!=pass&&changed[k]!=pass)continue;
                if(weight[i]+weight[j]+weight[k]==0)continue;
                auto n=[&](auto& v){return cross(sub(v[j],v[i]),sub(v[k],v[i]));};
                auto ref=n(posed);
                auto box=t.bounds(x,tri);
                auto hit=[&](auto& h){return !h.tree.empty()&&h.firstHit(0,tri,box,x)!=SIZE_MAX;};
                if((dot(ref,ref)>1.e-12f&&dot(ref,n(x))<0&&dot(ref,n(current))>=0)||hit(t)||hit(rollShell)||hit(sleeves)){
                    for(auto v:tri)factor[v]=std::min(factor[v],pass<3?.45f*weight[v]:0.f);
                    again=true;
                }
            }
            // Reduce only the endpoint pulling a link too far. Multiplying
            // both ends propagates a single pin down the whole strand.
            bool tension=false;
            for(int sweep=0;sweep<4;++sweep){
                bool moved=false;
                for(auto [i,j,cap,initial]:limits)if(weight[i]+weight[j]>0){
                    auto at=[&](size_t k){
                        if(factor[k]==weight[k])return x[k];
                        return add(current[k],mul(sub(x[k],current[k]),factor[k]/weight[k]));
                    };
                    auto a=at(i),b=at(j),d=sub(a,b);
                    if(dot(d,d)<=cap*cap)continue;
                    if(dot(d,d)<=dot(sub(current[i],current[j]),sub(current[i],current[j])))continue;
                    auto u=sub(a,current[i]),v=sub(current[j],b);
                    bool m=dot(d,u)>0,n=dot(d,v)>0;
                    auto grad=m?(n?add(u,v):u):v;
                    float c=dot(d,d)-cap*cap,f=dot(d,grad),g=dot(grad,grad);
                    float delta=c/std::max(1.e-12f,f+std::sqrt(std::max(0.f,f*f-c*g)));
                    float q=pass<6?std::clamp(1-1.07f*delta,0.f,.97f):0.f;
                    if(m||!n)factor[i]*=q;
                    if(n||!m)factor[j]*=q;
                    moved=tension=true;
                }
                if(!moved)break;
            }
            again|=tension;
            if(!again){
                for(auto i:active)if(weight[i])offset[i]=goal[i];
                return;
            }
        }
    }
    void solve(){
        ++ticks;
        if(rigidRest()){
            resetHistory();contacts=0;
            for(size_t i=0;i<cloth.size();++i){
                blend[i]=matrix(cloth[i].w);posed[i]=point(blend[i],cloth[i].rest);
                offset[i]={};correction[i]={};
            }
            for(auto shell:{&torso,&sleeves,&rollShell})refreshShell(*shell);
            return;
        }
        const bool follow=continuous&&followContactPose&&!sourceContact;
        bool extended=false;
        if(follow&&!priorOffsets.empty()&&priorSkin.size()==skin.size()){
            bool same=true;
            for(int k:used)if(priorSkin[k]!=skin[k]){same=false;break;}
            if(same)return;
        }
        auto drawn=follow?offset:std::vector<P>{};
        contacts=0;
        auto initialDeep=remainingDeep;
        auto initialRaw=rawDeep;
        bool nearSleeve=false,checkedSleeve=false;
        // Only the query point varies within this solve. Keep the division
        // in closest-point projection to preserve the original rounding.
        struct Segment {P start,axis;float denominator;};
        std::array<Segment,4> segments{};
        if(arms.size()>segments.size())throw std::runtime_error("Too many arm segments");
        for(size_t j=0;j<arms.size();++j){
            auto& a=arms[j];
            auto start=point(skin[a.a],a.start),axis=sub(point(skin[a.b],a.end),start);
            segments[j]={start,axis,std::max(1.e-9f,dot(axis,axis))};
        }
#if defined(_M_X64) || defined(__SSE2__)
        // Project up to four arm segments together. Preserve scalar x,y,z
        // addition order and the original division on the closest point.
        struct ArmLanes {
            __m128 start[3],axis[3],divisor,radius2,reach2;
            int mask{};
            __m128 distances(P p,__m128 (&radial)[3])const{
                __m128 q[3]{_mm_set1_ps(p[0]),_mm_set1_ps(p[1]),_mm_set1_ps(p[2])};
                auto term=[&](int k){return _mm_mul_ps(_mm_sub_ps(q[k],start[k]),axis[k]);};
                auto t=_mm_div_ps(_mm_add_ps(_mm_add_ps(term(0),term(1)),term(2)),divisor);
                t=_mm_min_ps(_mm_set1_ps(1.f),_mm_max_ps(_mm_setzero_ps(),t));
                for(int k=0;k<3;k++)radial[k]=_mm_sub_ps(q[k],_mm_add_ps(start[k],_mm_mul_ps(axis[k],t)));
                auto square=[&](int k){return _mm_mul_ps(radial[k],radial[k]);};
                return _mm_add_ps(_mm_add_ps(square(0),square(1)),square(2));
            }
        } lanes{};
        lanes.mask=(1<<arms.size())-1;
        auto load=[&](auto read,float pad=0.f){
            float a[4]{pad,pad,pad,pad};
            for(size_t j=0;j<arms.size();j++)a[j]=read(j);
            return _mm_loadu_ps(a);
        };
        for(int k=0;k<3;k++){
            lanes.start[k]=load([&](size_t j){return segments[j].start[k];});
            lanes.axis[k]=load([&](size_t j){return segments[j].axis[k];});
        }
        lanes.divisor=load([&](size_t j){return segments[j].denominator;},1.f);
        lanes.radius2=load([&](size_t j){return arms[j].radius*arms[j].radius;});
        lanes.reach2=load([&](size_t j){float r=arms[j].radius+.045f*scale;return r*r;});
#endif
        auto contact=[&](P rest,P p,P& direction,bool checkSleeve=false){
            float depth=0;
#if defined(_M_X64) || defined(__SSE2__)
            if(!lanes.mask)return depth;
            __m128 radial3[3];
            auto distances=lanes.distances(p,radial3);
            if(checkSleeve&&!nearSleeve){
                float reach=.16f*scale;
                auto limit=rest[1]>shoulder+.255f*scale?_mm_set1_ps(reach*reach):lanes.reach2;
                nearSleeve=(_mm_movemask_ps(_mm_cmplt_ps(distances,limit))&lanes.mask)!=0;
            }
            int active=_mm_movemask_ps(_mm_cmplt_ps(distances,lanes.radius2))&lanes.mask;
            if(!active)return depth;
            float d[4],xyz[3][4];_mm_storeu_ps(d,distances);
            for(int k=0;k<3;k++)_mm_storeu_ps(xyz[k],radial3[k]);
            for(size_t j=0;j<arms.size();++j)if(active&(1<<j)){
                auto& a=arms[j];float r2=d[j];P radial{xyz[0][j],xyz[1][j],xyz[2][j]};
#else
            for(size_t j=0;j<arms.size();++j){
                auto& a=arms[j];const auto& [start,axis,denominator]=segments[j];
                float t=std::clamp(dot(sub(p,start),axis)/denominator,0.f,1.f);
                auto radial=sub(p,add(start,mul(axis,t)));
                float r2=dot(radial,radial);
                // A loose sleeve reaches beyond the inner arm capsule.
                // Use the existing closest-point sample as a broad phase.
                // Only a real triangle crossing can move a lock.
                if(checkSleeve&&!nearSleeve){
                    float reach=rest[1]>shoulder+.255f*scale ? .16f*scale : a.radius+.045f*scale;
                    nearSleeve=r2<reach*reach;
                }
                if(r2>=a.radius*a.radius)continue;
#endif
                auto initial=sub(rest,closest(rest,a.start,a.end));
                float radius=std::min(a.radius,std::sqrt(dot(initial,initial)));
                float dist=std::sqrt(r2);
                if(radius-dist>depth){
                    depth=radius-dist;
                    // Avoid flipping a vertex sharply as the bone crosses it.
                    direction=mul(radial,1/std::max(dist,.006f*scale));
                }
            }
            return depth;
        };
        initialDepth.resize(cloth.size());
        for(size_t i=0;i<cloth.size();++i){
            auto& v=cloth[i];blend[i]=matrix(v.w);posed[i]=point(blend[i],v.rest);
            P dir{};float depth=contact(v.rest,posed[i],dir,true);
            initialDepth[i]=depth;
            rawDeep+=depth>.005f*scale;
            correction[i]=mul(dir,std::min(.020f*scale,depth));
        }
        // Distribute displacement over neighboring triangles, including UV seams.
        for(int pass=0;pass<2;++pass){
            std::fill(sums.begin(),sums.end(),P{});
            for(auto [x,y]:edges){sums[x]=add(sums[x],correction[y]);sums[y]=add(sums[y],correction[x]);}
            for(size_t i=0;i<cloth.size();++i)if(degree[i])
                correction[i]=add(mul(correction[i],.64f),mul(sums[i],.36f/degree[i]));
        }
        for(size_t i=0;i<cloth.size();++i){
            auto& v=cloth[i];P dir{};
            // Diffusion must not pull the interior of a lock back through
            // an arm. Project residual depth with a soft core near the axis.
            auto displacement=correction[i];
            if(initialDepth[i]==0 && displacement==P{})continue;
            float residual=contact(v.rest,add(posed[i],displacement),dir);
            if(residual>.002f*scale)
                displacement=add(displacement,mul(dir,.86f*(residual-.002f*scale)));
            correction[i]=displacement;
        }
        // Relax only newly stretched edges. Prefer moving the free endpoint,
        // keeping the contact on the outside of the arm where possible.
        for(int pass=0;pass<3;++pass)for(auto [x,y]:edges){
            if(correction[x]==correction[y])continue;
            auto edge=sub(posed[y],posed[x]);
            auto moved=add(edge,sub(correction[y],correction[x]));
            float length=std::sqrt(dot(moved,moved));
            float limit=1.095f*std::sqrt(dot(edge,edge))+.0007f*scale;
            if(length<=limit)continue;
            auto diff=mul(moved,(length-limit)/length);
            float l=dot(correction[x],correction[x]),r=dot(correction[y],correction[y]);
            float share=.15f+.7f*r/(l+r+1.e-12f);
            correction[x]=add(correction[x],mul(diff,share));
            correction[y]=sub(correction[y],mul(diff,1-share));
        }
        for(size_t i=0;i<cloth.size();++i){
            auto& v=cloth[i];P dir{};
            auto displacement=correction[i];
            // Check again after relaxation. Keep the original inverse for
            // signed zero components and still run all later surface tests.
            if(initialDepth[i]==0 && displacement==P{}){
                offset[i]=inverseVector(blend[i],displacement);
                ++tested;
                continue;
            }
            float residual=contact(v.rest,add(posed[i],displacement),dir);
            for(int step=0;step<3&&residual>.003f*scale;++step){
                displacement=add(displacement,mul(dir,.92f*(residual-.0025f*scale)));
                residual=contact(v.rest,add(posed[i],displacement),dir);
            }
            auto delta=inverseVector(blend[i],displacement);
            float length=std::sqrt(dot(delta,delta));
            float bound=.032f*scale*std::clamp((shoulder+.300f*scale-v.rest[1])/(.045f*scale),0.f,1.f);
            if(length>bound){delta=mul(delta,bound/length);++limited;}
            auto before=initialDepth[i];
            auto after=contact(v.rest,point(blend[i],add(v.rest,delta)),dir);
            if(!std::isfinite(length)||after>before+.0001f){delta={};after=before;}
            if(after>.005f*scale){
                auto candidate=delta;
                for(int j=0;j<12&&after>.004f*scale;++j){
                    P n{};
                    auto& m=blend[i];
                    float gap=contact(v.rest,point(m,add(v.rest,candidate)),n);
                    if(gap<=.003f*scale)break;
                    P grad{dot(col(m,0),n),dot(col(m,4),n),dot(col(m,8),n)};
                    candidate=add(candidate,mul(grad,(gap-.003f*scale)/std::max(1.e-6f,dot(grad,grad))));
                    float size=std::sqrt(dot(candidate,candidate));
                    if(!std::isfinite(size))break;
                    if(size>bound)candidate=mul(candidate,bound/size);
                    float d=contact(v.rest,point(m,add(v.rest,candidate)),n);
                    if(d<after){delta=candidate;after=d;}
                }
                // Near a capsule axis the gradient is ill-conditioned.
                // Keep the same bind-space radius and try other directions.
                if(after>.005f*scale){
                    for(int j=0;j<27;++j){
                        if(j==13)continue;
                        auto axis=unit({float(j%3-1),float(j/3%3-1),float(j/9-1)});
                        candidate=mul(axis,bound);
                        float d=contact(v.rest,point(blend[i],add(v.rest,candidate)),dir);
                        if(d<after){delta=candidate;after=d;}
                    }
                }
            }
            offset[i]=delta;
            if(dot(delta,delta)>1.e-12f){++contacts;peak=std::max(peak,std::sqrt(dot(delta,delta)));}
            remainingDeep+=after>.005f*scale;
            improved+=before>after+.001f;
            ++tested;
        }
        auto stepVertex=[&](size_t i,P correction,P& current){
            auto& v=cloth[i];auto& m=blend[i];
            auto delta=add(current,inverseVector(m,correction));
            float size=std::sqrt(dot(delta,delta));
            if(!std::isfinite(size))return point(m,add(v.rest,current));
            // A thick coat can already consume most of the normal motion
            // budget in bind pose. Only a verified overlap earns more room.
            float limit=ExternalTorso::patchLimit*scale+(rearClearance.empty()?0.f:rearClearance[i]*.75f);
            if(extended)limit=std::max(limit,.074f*scale);
            if(follow&&priorOffsets.size()==offset.size()){
                auto move=sub(delta,priorOffsets[i]);
                if(dot(move,move)<.0016f*scale*scale)limit=std::max(limit,std::sqrt(dot(priorOffsets[i],priorOffsets[i]))-.0003f*scale);
            }
            if(size>limit)delta=mul(delta,limit/size);
            auto q=point(m,add(v.rest,delta));P dir{};
            float intrusion=contact(v.rest,q,dir);
            // The original depth can only raise the allowance. A trial
            // within its lower bound needs no second capsule scan. A
            // positive intrusion supplies its own direction, so never let
            // the baseline query overwrite that correction direction.
            if(intrusion>.003f*scale){
                auto p=point(m,add(v.rest,current));
                P unused{};
                float allowed=std::max(.003f*scale,contact(v.rest,p,unused));
                if(intrusion<=allowed){current=delta;return q;}
                delta=add(delta,inverseVector(m,mul(dir,intrusion-allowed+.0001f*scale)));
                size=std::sqrt(dot(delta,delta));
                if(!std::isfinite(size)||size>limit)return p;
                q=point(m,add(v.rest,delta));
                if(contact(v.rest,q,dir)>allowed)return p;
            }
            current=delta;
            return q;
        };
        ContactSearch::ProjectVertex project{stepVertex,offset};
        const bool needSleeve=(nearSleeve||rawDeep>initialRaw||remainingDeep>initialDeep)&&!sleeves.tree.empty();
        bool prepared=false;
#if defined(_WIN32) && defined(_M_X64)
        // Prepare separate receivers while the torso pass runs. These jobs
        // neither read live offsets nor write any projected hair vertices.
        std::vector<P> input;
        ContactShellSample arm{sleeves,*this,input},roll{rollShell,*this,input};
        if(cloth.size()>=1024&&(needSleeve||!rollShell.tree.empty())){
            input.resize(cloth.size());
            for(size_t i=0;i<cloth.size();++i)input[i]=point(blend[i],add(cloth[i].rest,offset[i]));
            if(needSleeve)arm.start();
            roll.start();
            prepared=true;
        }
#endif
        // Rest intersections are not a standing request for a rear offset.
        // Check affected triangles against the current skinned torso first.
        bool refreshed=false;
        for(size_t i=0;i<rearClearance.size();++i)if(rearClearance[i]>0){
            if(sourceContact){
                if(!refreshed){refreshShell(torso);refreshed=true;}
                bool hit=false;
                for(auto face:torso.adjacent[i]){
                    auto& t=torso.locks[face];
                    if(torso.hit(0,t,torso.bounds(torso.moved,t),14,scale)){hit=true;break;}
                }
                if(!hit)continue;
            }
            project(i,mul(col(blend[i],8),-rearClearance[i]));
        }
        auto rawArm=sleeves.rawHits,rawRoll=rollShell.rawHits;
        std::vector<P> coldStart;
        if(follow)coldStart=offset;
        if(follow&&priorOffsets.size()==offset.size()){
            float most=0;
            for(size_t i=0;i<offset.size();++i){
                auto shift=sub(priorPoints[i],posed[i]);most=std::max(most,dot(shift,shift));
            }
            if(most>=.0064f*scale*scale)resetHistory();
            else if(!shoulderLocks.empty()||hadSleeve){
                auto from=priorOffsets;
                // Diffuse only the previous correction. Native Swing and the
                // current pose remain authoritative, including after a pause.
                constexpr float decay=.965f,margin=.00035f;
                for(int pass=0;pass<3;pass++){
                    std::fill(sums.begin(),sums.end(),P{});
                    for(auto [a,b]:edges){sums[a]=add(sums[a],from[b]);sums[b]=add(sums[b],from[a]);}
                    for(size_t i=0;i<offset.size();++i)if(degree[i])from[i]=add(mul(from[i],.56f),mul(sums[i],.44f/degree[i]));
                }
                for(size_t i=0;i<offset.size();++i){
                    auto d=sub(from[i],offset[i]);
                    float length=std::sqrt(dot(d,d));
                    if(length<=.0005f)continue;
                    float c=std::max(0.f,decay-margin/length);
                    if(!slip.empty())c*=1.f-.75f*slip[i];
                    if(length>.044f*scale)c*=.97f;
                    auto target=add(offset[i],mul(d,c));
                    auto here=point(blend[i],add(cloth[i].rest,offset[i]));
                    project(i,sub(point(blend[i],add(cloth[i].rest,target)),here));
                }
            }
        }
        slip.clear();
        if(follow)guideShoulder(project);
        auto previous=torso.remainingHits,initialSleeve=sleeves.remainingHits;
        torso.solve(*this,scale,project);
        // A raised arm can reach the crown where the capsule correction
        // fades. Also check near misses along the lifted arm. Never
        // trade an arm contact for a new torso intersection.
        if(needSleeve){
#if defined(_WIN32) && defined(_M_X64)
            arm.join();
#endif
            auto saved=offset;
            auto raw=sleeves.rawHits,left=sleeves.remainingHits;
            checkedSleeve=true;
            sleeves.solve(*this,scale,project,prepared);
            auto count=torso.crossings(*this,scale);
            if(count>torso.remainingHits-previous){
                // A sleeve pressing one lock into the body must not cancel
                // a valid release elsewhere. Back off only the offending
                // neighbourhood, then verify both surfaces before accepting.
                size_t initial=sleeves.rawHits-raw;
                size_t best=initial;
                auto original=torso.remainingHits-previous;
                auto remaining=original;
                for(int step=0;step<6&&count>original;++step){
                    // crossings() just classified every lock at this pose.
                    // Reuse that immutable classification while rolling back
                    // all incident nodes. A fixed point stays fixed on retry.
                    bool changed=false;
                    for(size_t f=0;f<torso.locks.size();++f)if(torso.hits[f]){
                        for(auto id:torso.locks[f]){
                            changed|=std::memcmp(&offset[id],&saved[id],sizeof(P))!=0;
                            offset[id]=saved[id];
                        }
                    }
                    if(!changed)break;
                    count=torso.crossings(*this,scale);
                }
                if(count<=original){
                    auto hits=sleeves.crossings(*this,scale);
                    if(hits<best){best=hits;remaining=count;saved=offset;}
                }
                offset=std::move(saved);
                torso.remainingHits=previous+remaining;
                sleeves.remainingHits=left+best;
            }else torso.remainingHits=previous+count;
            remainingDeep=initialDeep;
            for(size_t i=0;i<cloth.size();++i){
                P dir{};
                auto x=point(blend[i],add(cloth[i].rest,offset[i]));
                remainingDeep+=contact(cloth[i].rest,x,dir)>.005f*scale;
            }
        }
#if defined(_WIN32) && defined(_M_X64)
        roll.join();
#endif
        if(checkedSleeve&&(torso.remainingHits>previous||sleeves.remainingHits>initialSleeve))
            relaxResidual(previous,initialSleeve,project);
        auto baseline=rollShell.remainingHits;
        auto searchStart=std::chrono::steady_clock::now();
        std::vector<size_t> rollSeeds;
        releaseRoll(project,checkedSleeve,0,false,false,&rollSeeds,prepared);
        auto residual=[&]{return rollShell.remainingHits>baseline&&rollShell.remainingHits-baseline<=180;};
        auto mainHits=[&]{return checkedSleeve?sleeves.remainingHits-initialSleeve:0;};
        if(residual())releaseRoll<true>(project,true,0,false,false,&rollSeeds);
        if(residual())releaseRoll<true,true>(project,true,mainHits(),false,false,&rollSeeds);
        if(!transfer.empty()&&residual())releaseRoll<true,true,true>(project,true,mainHits(),false,false,&rollSeeds);
        if(rollShell.remainingHits>baseline)
            releaseRoll<true,true>(project,checkedSleeve,mainHits(),false,true,&rollSeeds);
        if(checkedSleeve&&sleeves.remainingHits>initialSleeve)
            relaxResidual<true>(previous,initialSleeve,project);
        // Retry residual main-sleeve patches using the same guarded transfer.
        if(checkedSleeve&&!transfer.empty()&&sleeves.remainingHits>initialSleeve&&
           sleeves.remainingHits-initialSleeve<=180)
            releaseRoll<true,true,true>(project,true,0,true);
        auto repairStart=std::chrono::steady_clock::now();
        sleeveSearchNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(repairStart-searchStart).count();
        // releaseRoll refits the helper once using these exact skin matrices.
        // All intervening operations can change hair offsets, not the sleeve.
        separateSurface(baseline,project,true);
        if(!sourceContact&&torso.remainingHits>previous&&sleeves.remainingHits==initialSleeve&&rollShell.remainingHits==baseline)
            releaseCollar(previous,checkedSleeve,project);
        if(follow&&torso.remainingHits==previous&&(sleeves.remainingHits>initialSleeve||rollShell.remainingHits>baseline)){
            extended=true;
            freeSleeve(initialSleeve,baseline,checkedSleeve,project);
        }
        // A warm start is never allowed to pin a lock in the collar. Retry
        // the original torso projection when it is the only unresolved shell.
        if(follow&&torso.remainingHits>previous&&sleeves.remainingHits==initialSleeve&&rollShell.remainingHits==baseline){
            auto warm=std::move(offset);offset=std::move(coldStart);
            auto hits=torso.remainingHits,raw=torso.rawHits;
            torso.remainingHits=previous;
            torso.solve(*this,scale,project);
            if(torso.remainingHits>previous)releaseCollar(previous,checkedSleeve,project);
            if(!checkedSleeve)sleeves.skinShell(*this);
            if(torso.remainingHits>=hits||sleeves.crossings(*this,scale)||rollShell.crossings(*this,scale)){
                offset=std::move(warm);torso.remainingHits=hits;
            }
            torso.rawHits=raw;
        }
        if(sourceContact)preserveRestPatches();
        followYaw(contact);
        if(sourceContact)easeContact();
        auto raw=std::move(priorPoints);
        if(follow){
            priorOffsets=offset;priorPoints=posed;priorSkin=skin;
            hadSleeve=sleeves.rawHits>rawArm||rollShell.rawHits>rawRoll;
        }
        if(follow&&torso.remainingHits==previous&&!sleeves.tree.empty()){
            // A trapped tip can stretch without crossing a triangle. Only retry
            // a severe outlier, using the same verified bounds as a release.
            size_t tip=SIZE_MAX;float excess=.022f*scale;
            for(auto [i,j]:edges){
                if(offset[i]==offset[j])continue;
                auto o=sub(offset[i],offset[j]);
                if(dot(o,o)<excess*excess)continue;
                auto p=point(blend[i],add(cloth[i].rest,offset[i]));
                auto q=point(blend[j],add(cloth[j].rest,offset[j]));
                auto e=sub(posed[i],posed[j]),d=sub(p,q);
                float len=std::sqrt(dot(e,e)),change=std::sqrt(dot(d,d))-len;
                if(change>excess&&change>.5f*len){
                    excess=change;tip=dot(offset[i],offset[i])>dot(offset[j],offset[j])?i:j;
                }
            }
            if(tip!=SIZE_MAX){
                extended=false;
                if(sleeves.remainingHits==initialSleeve&&rollShell.remainingHits==baseline)
                    freeSleeve(initialSleeve,baseline,checkedSleeve,project,tip);
                relaxOvershoot(project,checkedSleeve);
            }
        }
        if(follow){extended=false;easeStep(drawn,raw,checkedSleeve,project);}
        surfaceRepairNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now()-repairStart).count();
        for(auto d:offset)peak=std::max(peak,std::sqrt(dot(d,d)));
    }
};
}
