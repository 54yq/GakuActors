#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors::FingerFit::Surface {
inline RigPoint sub(RigPoint a,const RigPoint& b){
    for(int j=0;j<3;++j)a[j]-=b[j];
    return a;
}
inline RigPoint cross(RigPoint a,RigPoint b){
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
inline float dot(RigPoint a,RigPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}

struct Fan {
    std::map<RigPoint,int> edges;
    std::vector<std::pair<RigPoint,RigPoint>> sides;
    std::vector<std::pair<RigPoint*,RigWeight*>> copies;
    float angle{},longest{};
    bool boundary{},palmRim{};
    bool pointed()const{
        // Only a closed one-ring has a meaningful angular defect.
        return !boundary&&edges.size()>=4&&angle<3.84f&&
               std::all_of(edges.begin(),edges.end(),[](auto& e){return e.second==2;});
    }
    // Spread the curvature between the nail apex and the next row.
    // Stop near a 100-degree angle defect, the upper end of the
    // reference caps. Do not cross a fold to reach that target.
    float relief(RigPoint p,float sign,float length)const{
        float best=angle,amount=0;
        for(int step=1;step<=33;++step){
            float shift=step*.00005f;
            if(shift>length*.10f)break;
            auto q=p;q[0]-=sign*shift;
            float sum=0;
            for(auto [a,b]:sides){
                auto u=sub(a,q),v=sub(b,q),normal=cross(u,v);
                auto old=cross(sub(a,p),sub(b,p));
                if(dot(normal,old)<=.34f*dot(old,old))return amount;
                sum+=std::atan2(std::sqrt(dot(normal,normal)),dot(u,v));
            }
            if(sum<=best)break;
            amount=shift;best=sum;
            if(sum>=4.54f)break;
        }
        return amount;
    }
};
using Triangle=std::array<RigPoint,3>;
inline bool preservesArea(const Triangle& face,const std::map<RigPoint,RigPoint>& moved){
    Triangle q=face;
    bool changed=false;
    for(auto& p:q)if(auto it=moved.find(p);it!=moved.end()){p=it->second;changed=true;}
    if(!changed)return true;
    auto area=[](const Triangle& t){return cross(sub(t[1],t[0]),sub(t[2],t[0]));};
    auto a=area(face);
    return dot(a,a)>1.e-20f&&dot(a,area(q))>.32f*dot(a,a);
}

// Work in the already aligned lateral hand. Weld only for measurement:
// all UV copies receive the same displacement, and triangles stay intact.
inline void fit(ExternalRig& rig,const std::map<int,int>& digit,int palm,
                const int (&root)[4],const int (&hinge)[4],const int (&tip)[4],
                const RigPoint (&start)[4],const RigPoint (&middle)[4],
                const RigPoint (&end)[4],float sign){
    std::map<RigPoint,Fan> fans;
    std::vector<Triangle> faces;
    std::set<RigPoint> caps[4];
    for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None){
        if(std::none_of(part.skin.begin(),part.skin.end(),
                        [&](const auto& w){return digit.count(w.index[0]);}))continue;
        for(size_t i=0;i<part.skin.size();++i){
            auto& w=part.skin[i];
            auto it=digit.find(w.index[0]);
            if(it==digit.end())continue;
            auto& p=part.vertices.at(i);
            auto& fan=fans[p];
            if(!fan.copies.empty()&&fan.copies.front().second->index[0]!=w.index[0])fan.boundary=true;
            for(int k=1;k<4;++k)if(w.weight[k]>0&&w.index[k]!=palm&&!digit.count(w.index[k]))
                fan.boundary=true;
            fan.copies.emplace_back(&p,&w);
            if(w.index[0]==tip[it->second])caps[it->second].insert(p);
        }
        for(size_t j=2;j<part.triangles.size();j+=3){
            Triangle t;
            int fingers=0,palms=0;
            for(int k=0;k<3;++k){
                int id=part.triangles[j-2+k];
                fingers+=int(digit.count(part.skin.at(id).index[0]));
                palms+=part.skin[id].index[0]==palm;
                t[k]=part.vertices.at(id);
            }
            if(!fingers)continue;
            faces.push_back(t);
            for(int k=0;k<3;++k){
                auto it=fans.find(t[k]);
                if(it==fans.end())continue;
                auto& fan=it->second;
                if(fingers<3){
                    if(fingers+palms==3)fan.palmRim=true;
                    else fan.boundary=true;
                    continue;
                }
                auto a=t[(k+1)%3],b=t[(k+2)%3];
                ++fan.edges[a];++fan.edges[b];
                fan.sides.emplace_back(a,b);
                auto u=sub(a,t[k]),v=sub(b,t[k]),n=cross(u,v);
                fan.angle+=std::atan2(std::sqrt(dot(n,n)),dot(u,v));
                fan.longest=std::max(fan.longest,std::sqrt(std::max(dot(u,u),dot(v,v))));
            }
        }
    }
    std::map<RigPoint,RigPoint> moved;
    auto retract=[&](RigPoint p,float amount){
        auto q=p;q[0]-=sign*amount;moved[p]=q;
    };
    std::map<RigPoint,int> shared;
    for(auto& [p,fan]:fans){
        if(fan.boundary||fan.edges.empty())continue;
        auto& w=*fan.copies.front().second;
        int d=digit.at(w.index[0]);
        if(fan.palmRim&&w.index[0]!=root[d])continue;
        auto weight=[&](int id){
            float v=0;
            for(int k=0;k<4;++k)if(w.index[k]==id)v+=w.weight[k];
            return v;
        };
        if(w.index[0]==tip[d]){
            // A sparse nail apex can carry most of the cap curvature.
            // Move only the dorsal apex, never the contacting pad.
            float x=sign*(p[0]-end[d][0]);
            if(caps[d].size()>=5&&caps[d].size()<=12&&x>.010f&&x<.03f&&
               p[1]>end[d][1]&&w.weight[0]>.95f&&fan.pointed()&&
               std::none_of(caps[d].begin(),caps[d].end(),[&](auto q){return sign*(q[0]-p[0])>0;}))
                retract(p,fan.relief(p,sign,x));
        }else if(w.index[0]==hinge[d]){
            // Support a palmar crease stretched across three phalanges.
            float x=sign*(p[0]-middle[d][0]),depth=middle[d][1]-p[1];
            if(x>0&&x<.006f&&depth>.0025f&&fan.longest>.014f&&
               weight(root[d])>.35f&&weight(tip[d])>.02f){
                auto q=p;q[1]+=std::min(.0005f,.12f*depth);moved[p]=q;
            }
        }else{
            float x=sign*(p[0]-start[d][0]);
            for(int e:{d-1,d+1})if(e>=0&&e<4){
                if(!fan.palmRim&&weight(root[e])>.36f&&x>.014f&&weight(palm)>.02f)shared[p]=e;
                // The far side of a deep palmar web may follow only
                // the adjacent finger and its hinge. Shorten the free
                // span at the shared end, leaving the pad undisturbed.
                if(!fan.palmRim&&p[1]<start[d][1]&&x>.010f&&
                   weight(palm)>.02f&&weight(root[e])>.20f){
                    for(auto& [q,count]:fan.edges){
                        auto it=fans.find(q);
                        auto v=sub(q,p);
                        if(it==fans.end()||it->second.boundary||q[1]>=start[e][1]-.005f||
                           dot(v,v)<=.009f*.009f)continue;
                        auto& side=*it->second.copies.front().second;
                        if(side.index[0]!=root[e]||side.index[1]!=hinge[e]||
                           side.weight[1]<=.02f||side.weight[0]+side.weight[1]<.99999f)continue;
                        // A purely axial shift flattens the same web
                        // when the fingers splay during handover.
                        auto inward=sub(start[d],p);
                        float scale=std::min(.03f,.0005f/std::sqrt(dot(inward,inward)));
                        auto dest=p;
                        for(int j=0;j<3;++j)dest[j]+=scale*inward[j];
                        moved[p]=dest;
                        break;
                    }
                }
                // A broad dorsal web can remain anchored to the palm
                // while its opposite corner is already on a free digit.
                if(x<=.003f||x>=.008f||p[1]-start[d][1]<=.003f||fan.longest<=.011f||
                   weight(palm)<=.15f||weight(root[e])<=.05f||weight(root[e])>=.20f)continue;
                for(auto& [q,count]:fan.edges){
                    auto it=fans.find(q);
                    auto v=sub(q,p);
                    if(it==fans.end()||it->second.copies.front().second->index[0]!=root[e]||dot(v,v)>=.0001f)continue;
                    for(auto [pos,skin]:fan.copies){
                        int support=-1,other=-1;
                        for(int k=1;k<4;++k)if(skin->weight[k]>0){
                            if(skin->index[k]==palm)support=k;
                            if(skin->index[k]==root[e])other=k;
                        }
                        if(support<0||other<0)continue;
                        float mass=skin->weight[0]+skin->weight[other];
                        if(mass<=0||std::abs(1-mass-skin->weight[support])>1.e-6f)continue;
                        // Support the opposite digit without detaching
                        // the seam from the incident palm triangles.
                        float delta=.20f*skin->weight[support];
                        skin->weight[other]+=delta;skin->weight[support]-=delta;
                    }
                    break;
                }
            }
        }
    }
    // Short, mutually supported webs must move as a pair. Moving
    // either side alone amplifies the error on a sub-millimetre edge.
    std::vector<std::pair<RigPoint,RigPoint>> pairs;
    for(auto& [p,e]:shared)for(auto& [q,count]:fans.at(p).edges){
        auto v=sub(p,q);
        if(!(p<q)||dot(v,v)>=1.e-6f||!shared.count(q))continue;
        if(fans.at(q).copies.front().second->index[0]!=root[e]||
           fans.at(p).copies.front().second->index[0]!=root[shared.at(q)])continue;
        pairs.emplace_back(p,q);
        retract(p,.0016f);retract(q,.0016f);
    }
    // Reject a folded or collapsed patch without affecting distant digits.
    for(bool retry=true;retry&&!moved.empty();){
        retry=false;
        for(auto& t:faces)if(!preservesArea(t,moved)){
            for(auto& p:t)moved.erase(p);
            retry=true;
        }
        for(auto& [p,q]:pairs)if(moved.count(p)!=moved.count(q)){
            moved.erase(p);moved.erase(q);retry=true;
        }
    }
    for(auto& [p,q]:moved)for(auto [pos,skin]:fans.at(p).copies)*pos=q;
}
}
