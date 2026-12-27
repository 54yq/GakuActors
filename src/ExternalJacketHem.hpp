#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors {
// No carrier skirt: use the last complete circumferential row of swinging
// jacket bones. Adjacent panels share a quadratic B-spline even at the
// rear seam. The fourth influence is the belt, never a second simulator.
struct ExternalJacketHem {
    struct Knot { float angle, height; std::string name; int id{}; };
    std::vector<Knot> ring;
    RigPoint hip{};
    int belt{};

    bool prepare(const std::map<std::string,RigPoint>& pivots){
        hip=pivots.at("Hips");
        ring.clear();
        for(int level=1;level<=8;++level){
            std::vector<Knot> row;
            for(auto side:{"Left","Right"})for(auto sector:{"Front","FrontSide","BackSide","Back"}){
                auto key=std::string(side)+sector+"Jacket"+std::to_string(level)+"_S";
                auto it=pivots.find(key);
                if(it==pivots.end())continue;
                auto q=it->second;
                row.push_back({std::atan2(q[0]-hip[0],q[2]-hip[2]),q[1],key});
            }
            if(row.size()<6)break;
            std::sort(row.begin(),row.end(),[](const Knot& a,const Knot& b){return a.angle<b.angle;});
            float last=row.back().angle-6.28318531f;
            bool closed=true;
            for(auto& k:row){
                float arc=k.angle-last;
                if(!(arc>.01f&&arc<2.1f))closed=false;
                last=k.angle;
            }
            if(!closed)break;
            ring=std::move(row);
        }
        return !ring.empty()&&std::all_of(ring.begin(),ring.end(),[&](auto& k){return k.height<hip[1]-.01f;});
    }

    void distribute(RigPoint v,float mass,const auto& add)const{
        float x=v[0]-hip[0],z=v[2]-hip[2],angle=std::atan2(x,z);
        int count=int(ring.size()),k=0;
        while(k<count&&ring[k].angle<angle)++k;
        auto at=[&](int i)->const Knot&{return ring[(i+count)%count];};
        auto a=[&](int i){return at(i).angle+(i<0?-6.28318531f:i>=count?6.28318531f:0.f);};
        if(2*angle<a(k)+a(k-1))--k;
        float lo=.5f*(a(k-1)+a(k)),hi=.5f*(a(k)+a(k+1));
        float start=.5f*(a(k-2)+a(k-1)),end=.5f*(a(k+1)+a(k+2));
        float l=(hi-angle)*(hi-angle)/((hi-lo)*(hi-start));
        float r=(angle-lo)*(angle-lo)/((hi-lo)*(end-lo));
        float c=std::max(0.f,1-l-r);
        float height=at(k-1).height*l+at(k).height*c+at(k+1).height*r;
        // Taper the belt continuously and bound a panel's lever when it
        // extends beyond the carrier. Keep the three driver weights smooth.
        float span=std::max(.05f,hip[1]-height),drop=hip[1]-v[1];
        float t=std::clamp((drop+.5f*span)/(2.f*span),0.f,1.f);
        float depth=std::max(0.f,drop);
        // Bound rotational travel in all three directions. A wide or long
        // panel otherwise extrapolates the jacket's short lever, folding
        // adjacent triangles before the collision pass can respond.
        float reach=(x*x+z*z+depth*depth)/(3.f*span*span);
        float w=mass*t*t*(3.f-2.f*t)*.9f/std::sqrt(1.f+reach);
        add(belt,mass-w);
        add(at(k-1).id,w*l);add(at(k).id,w*c);add(at(k+1).id,w*r);
    }

    static bool jacket(const std::string& name){
        return name.ends_with("_S")&&name.find("Jacket")!=name.npos;
    }
    void fit(ExternalRig& rig,RigPlan& plan,const TargetRig& target,
             const std::map<std::string,RigPoint>& pivots,std::map<std::string,int>& ids,
             const std::vector<std::pair<size_t,size_t>>& panels){
        if(panels.empty()||rig.profile=="PMX"||!pivots.contains("Hips")||!ids.contains("Hips")||!prepare(pivots))return;
        bool bound=false;
        std::map<int,std::map<int,float>> votes;
        for(auto [p,j]:panels){
            auto& part=rig.parts[p];
            if(part.attachment!=ExternalPart::Attachment::None)continue;
            auto& w=part.skin[j];
            float mass=0;
            for(int s=0;s<4;++s)if(w.weight[s]>0&&jacket(plan.targets.at(w.index[s])))mass+=w.weight[s];
            if(!(mass>0))continue;
            if(!bound){
                belt=ids.at("Hips");
                for(auto& k:ring){
                    auto [it,fresh]=ids.emplace(k.name,int(plan.targets.size()));
                    if(fresh){plan.targets.push_back(k.name);plan.bones.push_back(target.at(k.name));}
                    k.id=it->second;
                }
                bound=true;
            }
            std::array<std::pair<float,int>,7> weights{};
            size_t count=0;
            auto add=[&](int id,float amount){
                if(!(amount>0))return;
                for(size_t i=0;i<count;++i)if(weights[i].second==id){weights[i].first+=amount;return;}
                weights.at(count++)={amount,id};
            };
            for(int s=0;s<4;++s)if(w.weight[s]>0&&!jacket(plan.targets[w.index[s]]))add(w.index[s],w.weight[s]);
            distribute(part.vertices[j],mass,add);
            std::sort(weights.begin(),weights.begin()+count,std::greater<>());
            float sum=0;
            for(int i=0;i<4;++i){
                auto [amount,id]=weights[i];
                sum+=amount;
                if(amount>0&&jacket(plan.targets[id]))
                    for(int s=0;s<4;++s)if(w.weight[s]>0&&jacket(plan.targets[w.index[s]]))
                        votes[w.index[s]][id]+=w.weight[s]*amount;
            }
            for(int i=0;i<4;++i){w.index[i]=weights[i].second;w.weight[i]=weights[i].first/sum;}
        }
        // Report the bone carrying the largest retained contribution rather
        // than the nearest unweighted pivot that seeded the assignment.
        for(auto& [source,name]:plan.secondary){
            if(!jacket(name))continue;
            auto it=votes.find(ids.at(name));if(it==votes.end())continue;
            float best=0;
            for(auto [id,w]:it->second)if(w>best){name=plan.targets[id];best=w;}
        }
        for(auto& b:plan.bindings)if(jacket(b.target)&&plan.secondary.contains(b.source))
            b.target=plan.secondary.at(b.source);
    }
};
}
