#pragma once
#include "ExternalCloth.hpp"
#include "GripChannels.hpp"

namespace GakuActors::pmx_model {
// A held prop uses the game's hand, but the private PMX skeleton has its
// own shoulder, elbow and wrist pivots. Align the grip by rotating the two
// arm segments, without moving the native prop or stretching either bone.
struct Grip {
    using C=ExternalCloth;
    using V=RigPoint;
    using M=RigMatrix;
    static constexpr M identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    struct Arm {
        int upper=-1,lower=-1,hand=-1;
        std::array<std::vector<int>,2> segments;
        std::vector<std::array<int,3>> fingers;
        int middle=-1;
    };
    std::array<Arm,2> arms;
    struct Sample {V rest;RigWeight weight;};
    std::map<int,std::vector<Sample>> samples;
    void capture(const ExternalRig& rig,const std::vector<V>& pivots,float scale){
        samples.clear();
        for(auto& arm:arms)if(arm.hand>=0){
            samples[arm.hand];
            for(auto& digit:arm.fingers)for(auto joint:digit)samples[joint];
        }
        std::set<std::pair<int,V>> seen;
        for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None)
            for(size_t j=0;j<part.skin.size();++j){
                auto& w=part.skin[j];int id=w.index[0];
                auto it=samples.find(id);if(it==samples.end()||it->second.size()>=256)continue;
                auto point=part.vertices[j],lever=C::sub(point,pivots[id]);
                if(C::dot(lever,lever)*scale*scale>.12f*.12f||!seen.emplace(id,point).second)continue;
                it->second.push_back({point,w});
            }
    }
    bool available()const{return arms[0].hand>=0||arms[1].hand>=0;}
    // During a two-hand transfer both palms meet the handle. A hand
    // releasing to a stand retains its native fractional influence.
    static float influence(std::array<float,2> weights,int side){
        float other=weights[1-side];
        if(!std::isfinite(other)||!std::isfinite(weights[side]))return 0;
        return std::clamp(weights[side]/std::max(50.f,100.f-std::min(weights[side],other)),0.f,1.f);
    }
    void prepare(const std::map<std::string,int>& keys,const std::vector<int>& joint,
                 const std::vector<int>& parents){
        arms={};
        for(int side=0;side<2;++side){
            std::string prefix=side?"Right":"Left";
            auto index=[&](const std::string& name){
                auto it=keys.find(prefix+name);
                return it==keys.end()||joint[it->second]<0?-1:it->second;
            };
            Arm arm;
            arm.upper=index("Arm");arm.lower=index("ForeArm");arm.hand=index("Hand");
            if(arm.upper<0||arm.lower<0||arm.hand<0)continue;
            // A twist bone between the anatomical pivots has to turn with
            // its segment, including on the original-weight BDEF path.
            auto span=[&](int start,int end,const char* name,int segment){
                auto& part=arm.segments[segment];
                part.push_back(start);
                if(parents[end]==start)return true;
                int roll=index(name);
                if(roll<0||parents[end]!=roll||parents[roll]!=start)return false;
                part.push_back(roll);
                return true;
            };
            if(!span(arm.upper,arm.lower,"Arm_Roll_H",0)||
               !span(arm.lower,arm.hand,"ForeArm_Roll_H",1))continue;
            for(auto& [key,id]:keys){
                if(key.starts_with(prefix+"ArmSleeve"))arm.segments[0].push_back(id);
                if(key.starts_with(prefix+"ForeArmSleeve"))arm.segments[1].push_back(id);
            }
            for(std::string name:{"HandThumb","HandIndex","HandMiddle","HandRing","HandPinky"}){
                int i=index(name+"1"),j=index(name+"2"),k=index(name+"3");
                if(i<0||j<0||k<0||parents[i]!=arm.hand||parents[j]!=i||parents[k]!=j)continue;
                arm.fingers.push_back({i,j,k});
                if(name=="HandMiddle")arm.middle=i;
            }
            arms[side]=std::move(arm);
        }
    }
    static M turn(V u,V v){
        u=C::unit(u);v=C::unit(v);
        float cosine=std::clamp(C::dot(u,v),-1.f,1.f);
        if(cosine<-.5f)return identity;
        auto axis=C::cross(u,v);
        M result=identity;
        for(int k:{0,4,8}){
            V e=C::col(identity,k),w=C::cross(axis,e);
            V r=C::add(C::add(e,w),C::mul(C::cross(axis,w),1.f/(1.f+cosine)));
            std::copy(r.begin(),r.end(),result.begin()+k);
        }
        return result;
    }
    // Use the PMX surface at the current pose, in the live handle's frame.
    // Rotate about the anatomical pivot. Never project individual vertices
    // onto the handle, which would split UV seams or flatten a glove.
    bool contact(std::vector<M>& correction,const std::vector<M>& pose,const std::vector<V>& pivots,
                 const M& handle,std::array<float,2> weights,bool palmOnly)const{
        bool changed=false;
        auto point=[&](int i){return C::point(pose[i],pivots[i]);};
        for(int side=0;side<2;++side){
            auto& arm=arms[side];int h=arm.hand;
            float factor=influence(weights,side);
            if(h<0||factor<=0||!samples.count(h))continue;
            auto fit=[&](int pivot,std::initializer_list<int> groups,bool close,float limit){
                V center=point(pivot),lever{},normal{};
                float gap=.022f;
                for(int group:groups)for(auto& s:samples.at(group)){
                    V p{};
                    for(int k=0;k<4;++k)if(s.weight.weight[k]>0)
                        p=C::add(p,C::mul(C::point(pose[s.weight.index[k]],s.rest),s.weight.weight[k]));
                    V local=C::point(handle,p);
                    if(local[1]<-.105f||local[1]>.043f)continue;
                    float dist=GripChannels::clearance(local);
                    if(!(dist<gap))continue;
                    gap=dist;lever=C::sub(p,center);
                    normal=C::inverseVector(handle,C::unit({local[0],0,local[2]}));
                }
                if(gap>=.022f||(!close&&gap>0)||std::abs(gap-.0001f)<.00003f)return identity;
                auto axis=C::unit(lever);
                auto radial=C::sub(normal,C::mul(axis,C::dot(normal,axis)));
                float denom=C::dot(radial,radial);
                if(!(denom>1.e-6f&&C::dot(lever,lever)>1.e-6f))return identity;
                V shift=C::mul(radial,(-gap+.0001f)*C::dot(normal,normal)/denom);
                float max=limit*std::sqrt(C::dot(lever,lever));
                shift=C::mul(shift,factor*std::min(1.f,max/std::sqrt(std::max(1.e-12f,C::dot(shift,shift)))));
                auto next=turn(lever,C::add(lever,shift));
                changed|=next!=identity;
                return next;
            };
            auto palm=fit(h,{h},false,.12f);
            correction[h]=C::compose(palm,correction[h]);
            if(palmOnly)continue;
            for(auto [i,j,k]:arm.fingers){
                auto turnFinger=fit(i,{i,j,k},true,.16f);
                for(int bone:{i,j,k})correction[bone]=C::compose(turnFinger,correction[bone]);
            }
        }
        return changed;
    }
    std::vector<M> solve(const std::vector<M>& pose,const std::vector<M>& carrier,
                         const std::vector<V>& pivots,const std::vector<V>& native,
                         float scale,std::array<float,2> weights)const{
        std::vector<M> correction;
        auto length=[](V v){return std::sqrt(C::dot(v,v));};
        auto point=[&](int i){return C::point(pose[i],pivots[i]);};
        for(int side=0;side<2;++side){
            auto& arm=arms[side];
            int h=arm.hand;
            if(h<0||!(weights[side]>0)||!std::isfinite(weights[side]))continue;
            float weight=influence(weights,side);
            V a=point(arm.upper),b=point(arm.lower),c=point(h);
            V target=C::mul(C::point(carrier[h],native[h]),1.f/scale);
            V delta=C::mul(C::sub(target,c),weight);
            V u=C::sub(b,a),v=C::sub(c,b),ac=C::sub(c,a),aim=C::add(ac,delta);
            float x=length(u),y=length(v),d=length(aim);
            if(!(weight>0&&x>.001f&&y>.001f&&d>.001f&&length(ac)>.001f))continue;
            // Transport the animation's bend plane onto the corrected ray.
            // At full extension there is no reliable pole to invent a bend.
            V ray=C::unit(ac),axis=C::unit(aim);
            if(C::dot(ray,axis)<0.f)continue;
            V pole=C::sub(u,C::mul(ray,C::dot(ray,u)));
            auto swing=turn(ray,axis);
            std::array<M,2> turns{swing,swing};
            if(length(pole)>1e-4f){
                d=std::clamp(d,std::max(.0001f,std::abs(x-y)),x+y);
                float along=(x*x-y*y+d*d)/(2*d);
                float height=std::sqrt(std::max(0.f,x*x-along*along));
                V elbow=C::add(C::mul(axis,along),C::mul(C::point(swing,C::unit(pole)),height));
                turns={turn(u,elbow),turn(v,C::sub(C::mul(axis,d),elbow))};
            }
            if(correction.empty())correction.resize(carrier.size(),identity);
            for(int k=0;k<2;++k)for(int i:arm.segments[k])correction[i]=turns[k];
            auto desired=[&](int i){return C::mul(C::point(carrier[i],native[i]),1.f/scale);};
            auto match=[&](int i,V lever,V dest){
                if(length(lever)<.001f||length(dest)<.001f)return;
                auto current=C::unit(lever),goal=C::unit(dest);
                if(C::dot(current,goal)<0)return;
                correction[i]=turn(current,C::add(current,C::mul(C::sub(goal,current),weight)));
            };
            if(arm.middle>=0)match(h,C::sub(point(arm.middle),c),C::sub(desired(arm.middle),target));
            for(auto [i,j,k]:arm.fingers){
                V p=C::add(target,C::point(correction[h],C::sub(point(i),c)));
                V first=C::sub(point(j),point(i)),last=C::sub(point(k),point(j));
                match(i,first,C::sub(desired(j),p));
                p=C::add(p,C::point(correction[i],first));
                match(j,last,C::sub(desired(k),p));
                auto toTip=C::sub(pivots[k],pivots[j]),toEnd=C::sub(native[k],native[j]);
                match(k,C::sub(C::point(pose[k],toTip),C::col(pose[k],12)),
                        C::sub(C::point(carrier[k],toEnd),C::col(carrier[k],12)));
            }
        }
        return correction;
    }
};
}
