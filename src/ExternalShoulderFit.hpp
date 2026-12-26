#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace GakuActors {
// Diffuse abrupt clavicle / humerus transitions without welding garment
// layers or spending a fifth influence. Work in the native lateral bind.
inline void FitShoulderBand(ExternalRig& rig,const std::map<std::string,int>& ids,
                            const std::map<std::string,RigPoint>& pivots){
    const bool pmx=rig.profile=="PMX";
    for(std::string side:{"Left","Right"}){
        auto arm=side+"Arm",shoulder=side+"Shoulder",roll=arm+"_Roll_H";
        if(!ids.count(arm)||!ids.count(shoulder)||
           !pivots.count(arm)||!pivots.count(side+"ForeArm"))continue;
        int bones[]{ids.at(shoulder),ids.at(arm),ids.count(roll)?ids.at(roll):-1};
        auto pivot=pivots.at(arm);
        float length=std::abs(pivots.at(side+"ForeArm")[0]-pivot[0]);
        if(length<.14f||length>.36f||std::abs(pivot[0])<.06f)continue;
        auto sat=[](float x){return std::clamp(x,0.f,1.f);};
        if(ids.count(roll))for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None)
            for(size_t j=0;j<part.skin.size();++j){
                auto& w=part.skin[j];
                if(std::find(bones,bones+3,w.index[0])==bones+3)continue;
                auto p=part.vertices.at(j);
                float scale=.21f/length;
                float x=(p[0]-pivot[0])*(pivot[0]<0?-scale:scale);
                float y=(p[1]-pivot[1])*scale,z=(p[2]-pivot[2])*scale;
                float amount=.37f*sat((.12f-std::abs(x))/.10f)*sat((.09f-std::hypot(y,z))/.03f)
                            *sat((y+.055f)/.035f);
                if(amount<=0)continue;
                float source[3]{},mass=0;
                std::array<std::pair<float,int>,4> result{};
                int other=0;
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    auto b=std::find(bones,bones+3,w.index[k]);
                    if(b==bones+3){result[3]={w.weight[k],w.index[k]};++other;}
                    else{source[b-bones]+=w.weight[k];mass+=w.weight[k];}
                }
                if(other>1||mass<=0)continue;
                float t=sat(.5f+(x-.003f)/.10f),twist=sat(x/.155f);
                // PMX helpers have already been resolved by their parent chain.
                // Adjust humeral twist without changing the total arm mass.
                if(pmx){
                    float upper=source[1]+source[2];
                    float axial=std::lerp(source[2],upper*twist,amount);
                    result[0]={source[0],bones[0]};
                    result[1]={upper-axial,bones[1]};
                    result[2]={axial,bones[2]};
                }else{
                    float target[]{1-t,t*(1-twist),t*twist};
                    for(int k=0;k<3;++k)
                        result[k]={std::lerp(source[k],mass*target[k],amount),bones[k]};
                }
                std::sort(result.rbegin(),result.rend());
                for(int k=0;k<4;++k){
                    w.weight[k]=result[k].first;w.index[k]=w.weight[k]>0?result[k].second:0;
                }
            }
        // The underside of the arm often jumps directly from torso to
        // upper arm, including on skeletons without a roll helper. Keep
        // mesh edges and identical skin copies together. Never weld
        // unrelated points just because two garment layers are close.
        if(!ids.count("Spine2")||!pivots.count(shoulder))continue;
        int chest=ids.at("Spine2"),lower=ids.count("Spine1")?ids.at("Spine1"):-1;
        int trunk=ids.count("Spine")?ids.at("Spine"):-1;
        struct Node{
            RigPoint p;
            std::array<float,4> w{};
            std::vector<std::pair<ExternalPart*,size_t>> copies;
            float mix=0,limit=0,grad=0,curve=0;
        };
        std::map<std::pair<RigPoint,std::array<float,4>>,int> known;
        std::vector<Node> nodes;
        std::set<std::pair<int,int>> edges;
        float scale=.21f/length;
        for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None){
            std::vector<int> index(part.skin.size(),-1);
            for(size_t i=0;i<part.skin.size();++i){
                auto& w=part.skin[i];auto p=part.vertices.at(i);
                if(std::abs(p[0]-pivot[0])*scale>.110f||std::abs(p[2]-pivot[2])*scale>.110f||
                   (p[1]-pivot[1])*scale<-.135f||(p[1]-pivot[1])*scale>.060f)continue;
                std::array<float,4> weight{};bool supported=true;
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    int id=w.index[k];
                    auto b=std::find(bones,bones+3,id);
                    if(b!=bones+3)weight[b-bones]+=w.weight[k];
                    else if(id==chest||id==lower||id==trunk)weight[3]+=w.weight[k];
                    else supported=false;
                }
                if(!supported)continue;
                auto [it,added]=known.emplace(std::make_pair(p,weight),int(nodes.size()));
                if(added)nodes.push_back({p,weight});
                index[i]=it->second;nodes[it->second].copies.emplace_back(&part,i);
            }
            for(size_t j=2;j<part.triangles.size();j+=3)for(int k=0;k<3;++k){
                int a=index.at(part.triangles[j-2+k]),b=index.at(part.triangles[j-2+(k+1)%3]);
                if(a>=0&&b>=0&&a!=b)edges.insert(std::minmax(a,b));
            }
        }
        if(edges.empty())continue;
        // Local bend envelope, in degrees. Clavicle elevation and reach,
        // followed by upper arm elevation, reach and axial rotation.
        // The only free variable transfers a bounded share to the clavicle.
        constexpr float angles[][5]={{0,0,-65,0,30},{0,-5,-45,-30,-65},{5,0,-55,-65,0},
            {15,-5,10,-30,-15},{25,-10,45,-45,-120},{25,0,55,0,-45}};
        auto rot=[](RigPoint p,float lift,float reach,float twist){
            auto turn=[&](int a,int b,float degrees){
                float c=std::cos(degrees*.017453293f),s=std::sin(degrees*.017453293f);
                float x=p[a]*c-p[b]*s;p[b]=p[b]*c+p[a]*s;p[a]=x;
            };
            turn(1,2,twist);turn(2,0,reach);turn(0,1,lift);return p;
        };
        auto dot=[](RigPoint a,RigPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
        struct Probe{RigPoint base,delta;};
        std::vector<std::array<Probe,std::size(angles)>> samples(nodes.size());
        float sign=pivot[0]<0?-1.f:1.f;
        float clavicleSpan=sign*(pivot[0]-pivots.at(shoulder)[0]);
        if(clavicleSpan<.05f||clavicleSpan>.16f)continue;
        for(size_t i=0;i<nodes.size();++i){
            auto& n=nodes[i];float x=(n.p[0]-pivot[0])*sign,y=n.p[1]-pivot[1],z=n.p[2]-pivot[2];
            n.limit=sat((.100f-std::abs(x)*scale)/.035f)*sat((.10f-std::abs(z)*scale)/.035f)*
                     sat((.038f-y*scale)/.035f)*sat((y*scale+.120f)/.035f);
            RigPoint rel{x,y,z};
            for(size_t j=0;j<std::size(angles);++j){
                auto [a,b,c,d,e]=angles[j];
                auto humerus=rot(rel,c,d,e),rollPose=rot(rel,c,d,e*.8f);
                auto clavicle=rot({clavicleSpan,0,0},a,b,0);
                auto armPose=rot(humerus,a,b,0),rollWorld=rot(rollPose,a,b,0),shoulderPose=rot(rel,a,b,0);
                auto& q=samples[i][j];
                for(int k=0;k<3;++k){
                    float body=rel[k]+(k?0:clavicleSpan)-clavicle[k];
                    float mixed=n.w[0]*shoulderPose[k]+n.w[1]*armPose[k]+n.w[2]*rollWorld[k]+n.w[3]*body;
                    q.base[k]=mixed+clavicle[k];
                    // Keep the PMX arm / roll lever intact in every probe.
                    // Only a torso share may move to the clavicle.
                    q.delta[k]=pmx?n.w[3]*(shoulderPose[k]-body):shoulderPose[k]-mixed;
                }
            }
        }
        // Damped edge-length fit with a penalty for folding. Leave
        // well-behaved edges and the original bind positions alone.
        constexpr float prior=1.5f,compression=1.5f;
        for(int iter=0;iter<14;++iter){
            for(auto& n:nodes){n.grad=prior*n.mix;n.curve=prior;}
            for(auto [i,j]:edges){
                auto& u=nodes[i];auto& v=nodes[j];
                if(!u.limit&&!v.limit)continue;
                float rest=std::hypot(u.p[0]-v.p[0],u.p[1]-v.p[1],u.p[2]-v.p[2]);
                if(rest<.0002f)continue;
                for(size_t f=0;f<std::size(angles);++f){
                    auto& a=samples[i][f];auto& b=samples[j][f];
                    RigPoint diff;
                    for(int k=0;k<3;++k)diff[k]=a.base[k]-b.base[k]+u.mix*a.delta[k]-v.mix*b.delta[k];
                    float len=std::sqrt(dot(diff,diff)),error=len-rest;
                    if(len<1.e-6f||std::abs(error)<.18f*rest)continue;
                    float unit=std::clamp(rest,.005f,.020f);
                    if(error<0)unit/=compression;
                    auto step=[&](Node& n,float projection){
                        float g=projection/(len*unit);
                        n.grad+=g*(error-std::copysign(.18f*rest,error))/unit;
                        n.curve+=g*g;
                    };
                    step(u,dot(diff,a.delta));step(v,-dot(diff,b.delta));
                }
            }
            for(auto& n:nodes)n.mix=std::clamp(n.mix-.47f*n.grad/n.curve,0.f,.50f*n.limit);
        }
        for(auto& n:nodes){
            float share=pmx?n.w[3]*n.mix:n.mix;
            if(share<.002f)continue;
            for(auto [part,vertex]:n.copies){
                auto dst=&part->skin[vertex];
                std::array<std::pair<float,int>,4> result{};
                int slot=-1;
                for(int k=0;k<4;++k){
                    int id=dst->index[k];
                    bool trunkBone=id==chest||id==lower||id==trunk;
                    result[k]={pmx&&!trunkBone?dst->weight[k]:dst->weight[k]*(1-n.mix),id};
                    if(!dst->weight[k]&&slot<0)slot=k;
                    if(dst->weight[k]&&dst->index[k]==bones[0])slot=k;
                }
                if(slot<0)continue; // Preserve all four existing influences.
                part->shoulderContact.try_emplace(vertex,*dst);
                result[slot].first+=share;result[slot].second=bones[0];
                std::sort(result.rbegin(),result.rend());
                for(int k=0;k<4;++k){
                    dst->weight[k]=result[k].first;dst->index[k]=dst->weight[k]>0?result[k].second:0;
                }
            }
        }
    }
}
}
