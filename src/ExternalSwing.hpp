#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors {
// Bind in the carrier's rest space. Only use transforms present on this
// costume, so Swing remains the sole owner of wind, collision and time.
class ExternalSwing {
    struct Anchor { float angle, height; int id; };
    std::vector<std::vector<Anchor>> rings;
    struct Hinge {int helper,other;float center,radius;int axis;};
    std::map<int,Hinge> flex;
    std::map<int,int> sleeves;
    struct Thigh{RigPoint hip,knee;int id;};
    std::vector<Thigh> legs;
    const TargetRig& target;
    RigPlan& plan;
    std::map<std::string,int>& indices;
    int hips,head,chest;
    float waist,scalp,shoulder,back,halfWidth;
    bool supportBack=false;
    bool continuousSupport=false;
    std::map<int,RigPoint> hairPivots;
    static float smooth(float v){v=unit(v);return v*v*(3.f-2.f*v);}
    int bind(const std::string& name){
        auto [it,inserted]=indices.emplace(name,int(plan.targets.size()));
        if(inserted){plan.targets.push_back(name);plan.bones.push_back(target.at(name));}
        return it->second;
    }
    static float unit(float v){return std::clamp(v,0.f,1.f);}
public:
    // A tiny change of angle can exchange the fourth ring bone and the
    // thigh. Keep the leg share continuous, reduce only the other drivers.
    static constexpr float panelSupport=.22f;
    static void retainLegs(auto& out,int count,int left,int right){
        if(count<=4)return; // descending positive weights
        int n=0;
        for(int i=0;i<count;++i)if(out[i].second==left||out[i].second==right){
            std::rotate(out.begin()+n,out.begin()+i,out.begin()+i+1);
            ++n;
        }
        if(!n)return; // Each driver occurs at most once.
        float fixed=0,ring=0;
        for(int i=0;i<n;++i)fixed+=out[i].first;
        for(int i=n;i<4;++i)ring+=out[i].first;
        if(ring>0&&fixed<1)
            for(int i=n;i<4;++i)out[i].first*=(1-fixed)/ring;
        std::sort(out.begin(),out.begin()+4,std::greater<>());
    }
    static void supportPanel(RigWeight& w,int bone,float amount){
        float current=0;
        for(int i=0;i<4;++i)if(w.index[i]==bone)current+=w.weight[i];
        if(!(current<amount&&amount<1.f))return;
        // Support is a target, not an extra layer over the ring fit.
        float share=(1-amount)/(1-current);
        std::array<std::pair<float,int>,5> slots{};
        int count=1;
        slots[0]={amount,bone};
        for(int i=0;i<4;++i)if(w.weight[i]>0&&w.index[i]!=bone)
            slots[count++]={w.weight[i]*share,w.index[i]};
        std::sort(slots.begin(),slots.begin()+count,std::greater<>());
        retainLegs(slots,count,bone,bone);
        for(int i=0;i<4;++i){w.index[i]=slots[i].second;w.weight[i]=slots[i].first;}
    }
    ExternalSwing(const TargetRig& t,const std::map<std::string,RigPoint>& pivots,
                  RigPlan& p,std::map<std::string,int>& ids,const std::string& profile,bool needSkirt)
        :target(t),plan(p),indices(ids){
        hips=bind("Hips");head=bind("Head");
        chest=t.count("Spine2")?bind("Spine2"):hips;
        waist=pivots.at("Hips")[1];scalp=pivots.at("Head")[1];
        shoulder=pivots.at("LeftArm")[1];
        halfWidth=std::abs(pivots.at("LeftArm")[0]);
        back=pivots.at("Head")[2];
        supportBack=t.count("Spine2")&&scalp>shoulder;
        for(auto& [name,id]:ids)
            if(name.ends_with("_S")&&name.find("Hair")!=std::string::npos)
                hairPivots.emplace(id,pivots.at(name));
        // Native half-angle helpers keep a cross-section through the bend.
        // Use only a helper located at the actual joint on this carrier.
        for(std::string side:{"Left","Right"}){
            for(bool arm:{false,true}){
                // MLTD uses a broad two-bone sleeve. Dense roll chains and
                // rigid cuffs in the other profiles already span the elbow.
                if(arm&&profile!="MLTD")continue;
                if(!arm&&profile=="SCSP")continue;
                auto key=side+(arm?"ForeArm":"Leg"),helper=key+"_H";
                if(!t.count(helper))continue;
                int axis=arm?0:1;
                float center=pivots.at(key)[axis];
                if(std::abs(pivots.at(helper)[axis]-center)>.01f)continue;
                auto parent=side+(arm?"Arm":"UpLeg");
                if(ids.count(helper)||!ids.count(parent)||!ids.count(key))continue;
                for(auto name:{parent,key})
                    flex[ids.at(name)]={bind(helper),ids.at(name==key?parent:key),center,arm?.058f:.077f,axis};
            }
            auto roll=side+"Arm_Roll_H";
            for(auto& [name,id]:ids)if(name.starts_with(side+"Arm")&&name.ends_with("Ribbon1_S"))
                sleeves[id]=bind(t.count(roll)?roll:side+"Arm");
        }
        continuousSupport=profile!="PMX";
        if(!needSkirt)return;
        for(std::string side:{"Left","Right"})
            legs.push_back({pivots.at(side+"UpLeg"),pivots.at(side+"Leg"),bind(side+"UpLeg")});
        for(int level=1;level<=8;++level){
            std::vector<Anchor> row;
            for(auto side:{"Left","Right"})for(auto sector:{"Front","FrontSide","BackSide","Back"}){
                auto name=std::string(side)+sector+"Skirt"+std::to_string(level)+"_S";
                if(auto it=pivots.find(name);it!=pivots.end()){
                    auto q=it->second;
                    row.push_back({std::atan2(q[0],q[2]),q[1],bind(name)});
                }
            }
            if(row.size()<6)break;
            std::sort(row.begin(),row.end(),[](auto a,auto b){return a.angle<b.angle;});
            rings.push_back(std::move(row));
        }
    }
    void fit(const RigPoint& v,RigWeight& weights,bool fixedHair=false,bool strandMesh=false) const {
        float skirt=0;
        std::array<std::pair<float,int>,12> out{};
        int count=0;
        auto add=[&](int id,float w){
            if(w<=0)return;
            for(int i=0;i<count;++i)if(out[i].second==id){out[i].first+=w;return;}
            out.at(count++)={w,id};
        };
        for(int j=0;j<4;++j){
            int id=weights.index[j];float w=weights.weight[j];
            if(w<=0)continue;
            auto& name=plan.targets[id];
            if(fixedHair&&(id==head||hairPivots.count(id))){add(head,w);continue;}
            if(auto it=flex.find(id);it!=flex.end()){
                auto h=it->second;
                float t=unit(1-std::abs(v[h.axis]-h.center)/h.radius);
                // Transfer equal portions of both influences. A rigid cuff
                // or a long triangle crossing the hinge retains its anchor.
                if(h.axis==0){
                    float blend=.82f*t*t*(3-2*t)*w;
                    add(h.helper,blend);w-=blend;
                }else for(int k=0;k<4;k++)if(weights.index[k]==h.other){
                    float blend=.82f*t*t*(3-2*t)*std::min(w,weights.weight[k]);
                    add(h.helper,blend);w-=blend;break;
                }
            }
            // A side or front chain on a short carrier can also drive a
            // rear lock. Use its bind position, not the carrier chain name.
            // Distribute the long lever across the nape and thorax while
            // leaving the remaining weight on the original Swing chain.
            const float original=w;
            if(supportBack&&(name.find("Hair")!=std::string::npos||id==head)){
                float scale=std::clamp((scalp-shoulder)/.106f,.75f,1.35f);
                float hang=(shoulder-v[1])/scale;
                float rear=(back-v[2])/scale;
                float follow=smooth((hang+.099f)/.186f)*smooth((rear-.015f)/.062f);
                // Imported curls can extend well outside the carrier shoulder.
                // Their swing lever includes the lateral offset, not only height.
                float lateral=std::abs(v[0])/scale;
                float reach=smooth((lateral-.075f)/.105f)*smooth((hang+.103f)/.160f)
                            *smooth((rear-.004f)/.038f);
                // A long side lock can straddle the front/back boundary.
                // Widen the transition only well below and outside the shoulder.
                if(continuousSupport&&!fixedHair){
                    float side=smooth((lateral-.145f)/.12f)*smooth((hang-.07f)/.195f);
                    reach=std::max(reach,side*smooth((rear+.15f)/.17f));
                }
                float support=std::max((.68f+.12f*smooth(hang/.19f))*follow,.77f*reach);
                // Forward locks rotate through the chest when only Head follows
                // a bow. Fade at the arm line so raised arms can pass outside.
                if(strandMesh&&!fixedHair){
                    float front=smooth((hang+.085f)/.135f)*smooth((-rear-.05f)/.05f);
                    float inner=smooth((1.08f*halfWidth-std::abs(v[0]))/(.055f*scale));
                    support=std::max(support,.8f*front*inner);
                }
                add(chest,w*support);w*=1-support;
            }
            if(!name.ends_with("_S")){add(id,w);continue;}
            if(auto it=sleeves.find(id);it!=sleeves.end()){add(it->second,w*.8f);w*=.2f;}
            if(!rings.empty()&&name.find("Skirt")!=std::string::npos){skirt+=w;continue;}
            if(name.find("Cloth")!=std::string::npos||name.find("BackRibbon")!=std::string::npos){
                bool belt=name.find("Cloth")!=std::string::npos;
                float swing=.45f*unit(((belt?waist+.12f:scalp-.1f)-v[1])/.17f);
                add(belt?hips:chest,w*(1-swing));w*=swing;
            }else if(name.find("Hair")!=std::string::npos){
                // A short native bob can drive long imported hair. Limit
                // leverage beyond the carrier's hair tips, keep roots pinned.
                float hang=scalp-v[1];
                float swing=std::min(1.f,.22f/std::max(.22f,hang))*
                    (.35f+.65f*unit((.155f+hang)/.105f));
                // A fringe chain may be driving a much longer side lock.
                // Bound the weighted rotation radius, including lateral reach.
                if(auto it=hairPivots.find(id);it!=hairPivots.end()){
                    float d2=0;
                    for(int c=0;c<3;c++){float d=v[c]-it->second[c];d2+=d*d;}
                    float radius=std::clamp((scalp-shoulder)*.65f,.05f,.085f);
                    if(d2>radius*radius&&w>0)swing=std::min(swing,(original/w)*radius/std::sqrt(d2));
                }
                add(head,w*(1-swing));w*=swing;
            }
            add(id,w);
        }
        if(skirt>0){
            // Close-fitting panels need support from the moving thigh
            // inside a loose carrier skirt. Leave wide hems on Swing.
            for(auto& leg:legs){
                auto a=leg.hip,b=leg.knee;
                float length=a[1]-b[1];
                if(length<.05f)continue;
                float u=(a[1]-v[1])/length;
                if(u<=0||u>=1||a[0]*v[0]<=0)continue;
                float r=std::hypot(v[0]-std::lerp(a[0],b[0],u),v[2]-std::lerp(a[2],b[2],u));
                float radius=std::abs(a[0])*(1.05f-.38f*u);
                // Ease in over the upper thigh. A steep jump at the hip
                // folds neighbouring cloth vertices before contact starts.
                // PMX uses the original support with its own body solver.
                float gain=continuousSupport?panelSupport:.86f;
                float ramp=continuousSupport?.35f:.082f;
                float support=gain*unit((radius*1.75f-r)/std::max(.01f,radius*1.15f))*
                              smooth(u/ramp)*unit((1-u)/.22f)*unit(std::abs(v[0])/.055f);
                add(leg.id,skirt*support);skirt*=1-support;
            }
            // Interpolate around the closed ring, including the rear seam,
            // then between levels. Hard nearest-chain snaps split wide panels.
            const float angle=std::atan2(v[0],v[2]);
            struct Pair{int a,b;float t,h;};
            auto at=[&](const std::vector<Anchor>& r){
                size_t j=0;while(j<r.size()&&r[j].angle<angle)++j;
                Anchor a=r[j?j-1:r.size()-1],b=r[j%r.size()];
                if(!j)a.angle-=6.28318531f;
                if(j==r.size())b.angle+=6.28318531f;
                float t=unit((angle-a.angle)/std::max(.0001f,b.angle-a.angle));
                return Pair{a.id,b.id,t,std::lerp(a.height,b.height,t)};
            };
            auto upper=at(rings.front()),lower=upper;
            for(size_t j=1;j<rings.size()&&v[1]<lower.h;++j){upper=lower;lower=at(rings[j]);}
            float t=unit((upper.h-v[1])/std::max(.001f,upper.h-lower.h));
            float free=unit((waist+.055f-v[1])/.11f);
            // Bound the lever on long trailing panels past the last ring.
            if(lower.h>v[1]&&lower.h<waist)
                free*=std::clamp((waist-lower.h+.06f)/(waist-v[1]+.06f),.6f,1.f);
            add(hips,skirt*(1-free));
            auto blend=[&](Pair r,float amount){add(r.a,amount*(1-r.t));add(r.b,amount*r.t);};
            blend(upper,skirt*free*(1-t));blend(lower,skirt*free*t);
        }
        if(!count)throw std::runtime_error("Empty swing weights");
        std::sort(out.begin(),out.begin()+count,std::greater<>());
        if(continuousSupport&&skirt>0&&legs.size()==2)retainLegs(out,count,legs[0].id,legs[1].id);
        float sum=0;
        for(int i=0;i<4;i++)sum+=out[i].first;
        for(int i=0;i<4;i++){weights.index[i]=out[i].second;weights.weight[i]=out[i].first/sum;}
    }
};
}
