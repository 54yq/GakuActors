#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors {
// Fit long locks in the carrier's bind space. Keep native Swing targets and
// the head/strand ratio while easing the transition to thorax support.
struct RearHairFit {
    using Mix=std::map<int,float>;
    static float smooth(float u){u=std::clamp(u,0.f,1.f);return u*u*(3-2*u);}
    static RigWeight pack(const Mix& mix){
        std::vector<std::pair<float,int>> sorted;
        for(auto [id,w]:mix)if(w>0)sorted.emplace_back(w,id);
        std::sort(sorted.rbegin(),sorted.rend());sorted.resize(4);
        float sum=0;for(auto [w,id]:sorted)sum+=w;
        if(!(sum>0))throw std::runtime_error("Empty strand binding");
        RigWeight result;
        for(int i=0;i<4;i++){
            result.index[i]=sorted[i].second;
            result.weight[i]=sorted[i].first/sum;
        }
        return result;
    }
    static float clearance(const ExternalRig& rig,RigPoint shoulder,float width){
        // Wings can be shown or hidden without rebinding. Reserve room
        // behind their roots in both states. Ignore feathers out at the tips.
        if(rig.profile=="SCSP")return 0; // source reflection sphere
        float depth=0;
        for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::Wings)
            for(auto& p:part.vertices)if(std::abs(p[0])<2.8f*width&&
                p[1]<shoulder[1]&&p[1]>shoulder[1]-2.6f*width)
                depth=std::max(depth,-p[2]);
        return std::clamp(depth-.56f*width,.1f*width,1.14f*width);
    }
    static void apply(ExternalPart& part,int chest,int head,float shoulderY,float width,float reserve,int wingJoint=-1){
        bool hasFront=false,hasBack=false;
        for(auto& p:part.vertices){
            hasFront|=p[1]<shoulderY-.36f*width&&p[2]>.58f*width;
            hasBack|=p[1]<shoulderY-.45f*width&&p[2]<-.5f*width;
        }
        if(!hasBack&&!hasFront)return;
        struct Node {RigPoint p;RigWeight w;float fade;std::set<size_t> neighbours;float fittedZ=0;};
        std::vector<Node> nodes;
        std::map<RigPoint,size_t> positions;
        std::vector<size_t> ids;
        for(size_t i=0;i<part.skin.size();++i){
            auto& p=part.vertices[i];
            auto [it,first]=positions.emplace(p,nodes.size());
            ids.push_back(it->second);
            float rear=hasBack?smooth((-p[2]/width-.27f)/.71f):0;
            float front=hasFront?smooth((p[2]/width-.22f)/.49f):0;
            float drop=(shoulderY-p[1])/width;
            float fade=(front+rear)*smooth((drop+1.43f)/.8f);
            if(first){
                auto w=part.skin[i];
                if(fade>0){
                    Mix mix;
                    for(int j=0;j<4;j++)if(w.weight[j]>0)mix[w.index[j]]+=w.weight[j];
                    float old=mix[chest];
                    float fall=front>0?.85f*smooth((drop+1.12f)/2.19f):.92f*smooth((drop+1.52f)/2.59f);
                    float support=std::lerp(old,fall,(front>0?.8f:.86f)*fade);
                    if(old>=.9999f)mix={{head,1-support}};
                    else for(auto& [id,v]:mix)v*=(1-support)/(1-old);
                    mix[chest]=support;
                    w=pack(mix);
                }
                nodes.push_back({p,w,fade,{}});
            }
            p[2]-=reserve*rear*smooth((3.39f+p[2]/width)/2.1f)*smooth((drop+1.07f)/1.96f);
            nodes[it->second].fittedZ=p[2];
        }
        // Only diffuse across sewn edges. Coincident triangle corners
        // share one solution, even on double-sided PMX meshes.
        for(size_t i=0;i+2<part.triangles.size();i+=3)for(int j=0;j<3;j++){
            auto a=ids.at(part.triangles[i+j]),b=ids.at(part.triangles[i+(j+1)%3]);
            if(a!=b){nodes[a].neighbours.insert(b);nodes[b].neighbours.insert(a);}
        }
        std::vector<RigWeight> next(nodes.size());
        for(int pass=0;pass<2;pass++){
            for(size_t i=0;i<nodes.size();i++){
                auto& row=nodes[i];auto& w=row.w;
                if(!row.fade||row.neighbours.empty()){next[i]=w;continue;}
                float sum=0;
                Mix mix;
                for(auto j:row.neighbours){
                    auto& other=nodes[j].w;
                    float overlap=0;
                    for(int a=0;a<4;a++)for(int b=0;b<4;b++)
                        if(w.index[a]==other.index[b])overlap+=std::min(w.weight[a],other.weight[b]);
                    float gain=std::clamp(3*(1-overlap),0.f,1.f);
                    // A sparse strip can have a single diagonal from
                    // scalp to tip. Do not short-circuit the whole fall.
                    float length2=0;
                    for(int k=0;k<3;k++){
                        float d=row.p[k]-nodes[j].p[k];length2+=d*d;
                    }
                    gain*=smooth(2.f-std::sqrt(length2)/width);
                    sum+=gain;
                    for(int a=0;a<4;a++)if(other.weight[a]>0)mix[other.index[a]]+=gain*other.weight[a];
                }
                float rate=.52f*row.fade/std::max(1.f,sum);
                for(auto& [id,mass]:mix)mass*=rate;
                for(int j=0;j<4;j++)if(w.weight[j]>0)mix[w.index[j]]+=(1-sum*rate)*w.weight[j];
                next[i]=pack(mix);
            }
            for(size_t i=0;i<nodes.size();i++)nodes[i].w=next[i];
        }
        // Measure overlap after reserving clearance. The source depth
        // underestimates the reach of locks moved behind the wing root.
        if(wingJoint>=0&&hasBack)for(auto& node:nodes){
            const auto& p=node.p;
            float gain=.47f*smooth(((shoulderY-p[1])/width+.36f)/2.23f)*
                       smooth((-node.fittedZ/width-.8f)/1.07f)*smooth((std::abs(p[0])/width-.85f)/1.47f);
            if(gain<=0)continue;
            Mix mix;
            for(int i=0;i<4;i++)mix[node.w.index[i]]+=node.w.weight[i]*(1-gain);
            mix[wingJoint]+=gain;
            node.w=pack(mix);
        }
        for(size_t i=0;i<ids.size();i++)if(nodes[ids[i]].fade>0)part.skin[i]=nodes[ids[i]].w;
    }
};
}
