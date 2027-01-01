#pragma once
#include "ExternalPmx.hpp"
#include "ExternalCloth.hpp"
#include "PmxBdef.hpp"
#include "PmxGrip.hpp"
#include "ExternalProportion.hpp"
#include <functional>

namespace GakuActors::pmx_model {
// A private skeleton under the imported actor. The game supplies absolute
// bind-relative rotations, never joint lengths or a new bind shape.
struct Stage {
    using V=RigPoint;
    using M=RigMatrix;
    using C=ExternalCloth;
    static constexpr M eye{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    std::vector<TargetBone> native;
    std::vector<V> pivots,carrierPivots;
    std::vector<int> parents,order,joint;
    std::vector<Grant> grants;
    std::vector<bool> secondary;
    // Corrections are in bind space. Only the live game skeleton uses them.
    // An authored PMX pose is already expressed in the model's own rest frame.
    enum class Input { Source, Native };
    std::vector<M> nativeRest;
    float displayScale=1;
    Grip grip;
    int torso=-1;
    // Transfer only simulated sleeve chains to native sleeve bones. The
    // driven arm is established by ancestry, never by a spatial guess at
    // which hand is closest to the hem of a long hanging sleeve.
    static std::map<int,std::string> sleeves(const ExternalRig& rig,const SourceTables& tab,
                                             const TargetRig& target){
        std::map<int,std::string> result;
        const int n=int(rig.bones.size());
        if(tab.dynamicBones.size()!=size_t(n)||tab.parents.size()!=size_t(n))return result;
        for(int i=0;i<n;++i){
            if(!tab.dynamicBones[i]||!containsAny(folded(rig.bones[i]),{"袖","sleeve","そで","ソデ"}))continue;
            int p=i,depth=0;
            while(p>=0&&p<n&&depth<n&&!humanoid(rig.bones[p])){
                if(secondaryBone(rig.bones[p]))break;
                ++depth;p=tab.parents[p];
            }
            if(p<0||p>=n||!depth||depth==n)continue;
            auto& arm=rig.bones[p];
            if(arm!="LeftArm"&&arm!="RightArm"&&arm!="LeftForeArm"&&arm!="RightForeArm")continue;
            std::string prefix=arm+"Sleeve";
            if(!target.count(arm)||!target.count(prefix+"1_S"))continue;
            int link=1;
            while(link<depth&&target.count(prefix+std::to_string(link+1)+"_S"))++link;
            result.emplace(i,prefix+std::to_string(link)+"_S");
        }
        return result;
    }
    int hips=-1;
    static M translation(V p){
        auto m=eye;
        std::copy(p.begin(),p.end(),m.begin()+12);
        return m;
    }
    static V origin(const M& m){
        return C::inverseVector(m,C::mul(C::col(m,12),-1));
    }
    static M rotation(M m){
        m[12]=m[13]=m[14]=0;
        return m;
    }
    // A changing scale on a carrier limb must not change a PMX bone length.
    // Preserve the joint's current origin while removing inherited shear.
    static M rigid(const M& m,V pivot){
        auto x=C::unit(C::col(m,0));
        auto z=C::unit(C::cross(x,C::col(m,4)));
        auto y=C::cross(z,x);
        if(!(C::dot(y,y)>.999f&&C::dot(z,C::col(m,8))>0))
            throw std::runtime_error("Degenerate PMX motion input");
        M r=eye;
        for(int k=0;k<3;++k){r[k]=x[k];r[k+4]=y[k];r[k+8]=z[k];}
        auto t=C::sub(C::point(m,pivot),C::point(r,pivot));
        std::copy(t.begin(),t.end(),r.begin()+12);
        return r;
    }
    static M relative(const M& a,const M& b){
        if(a==b)return eye;
        M r=eye;
        for(int i=0;i<3;++i)for(int j=0;j<3;++j)r[i*4+j]=a[j*4+i];
        return C::compose(r,b);
    }
    void calibrate(const std::map<std::string,int>& keys){
        grip.prepare(keys,joint,parents);
        nativeRest.assign(native.size(),eye);
        displayScale=1;
        auto real=[&](const char* key){
            auto it=keys.find(key);
            return it==keys.end()||joint[it->second]<0?-1:it->second;
        };
        torso=real("Spine");
        if(torso<0)torso=real("Spine2");
        const int h=real("Head"),l=real("LeftFoot"),r=real("RightFoot");
        if(h>=0&&l>=0&&r>=0&&real("Hips")>=0)
            displayScale=ExternalProportion::fit(pivots[h],pivots[hips],pivots[l],pivots[r],carrierPivots[h]);
        // Preserve near-matching chains, including natural stance and small
        // differences in joint placement. Evaluate the gate once, not per pose.
        constexpr float close=.99756405f; // cos(4 degrees)
        struct Alignment {M turn=eye;float cosine=1;bool valid=false;};
        auto segment=[&](const std::string& start,const std::string& end,bool horizontal=false){
            Alignment a;
            auto first=keys.find(start),last=keys.find(end);
            if(first==keys.end()||last==keys.end())return a;
            int i=first->second,j=last->second;
            if(joint[i]<0||joint[j]<0)return a; // never infer from synthetic pivots
            auto u=C::sub(pivots[j],pivots[i]);
            auto v=C::sub(carrierPivots[j],carrierPivots[i]);
            if(horizontal)u[1]=v[1]=0;
            if(!(C::dot(u,u)>1e-6f&&C::dot(v,v)>1e-6f))return a;
            u=C::unit(u);v=C::unit(v);
            a.cosine=std::clamp(C::dot(u,v),-1.f,1.f);
            // Reversed endpoints cannot establish a reliable twist axis.
            if(!(a.cosine>-.5f))return a;
            a.valid=true;
            if(a.cosine>=.9999999f)return a;
            const V axis=C::cross(u,v);
            for(int k:{0,4,8}){
                const V e=C::col(eye,k),w=C::cross(axis,e);
                const V column=C::add(C::add(e,w),C::mul(C::cross(axis,w),1.f/(1.f+a.cosine)));
                std::copy(column.begin(),column.end(),a.turn.begin()+k);
            }
            return a;
        };
        for(std::string side:{"Left","Right"}){
            auto upper=segment(side+"Arm",side+"ForeArm");
            auto lower=segment(side+"ForeArm",side+"Hand");
            auto thigh=segment(side+"UpLeg",side+"Leg");
            auto shin=segment(side+"Leg",side+"Foot");
            // Heel heights and toe pivot depths are authored geometry. Only
            // transfer horizontal heading, never flatten a shoe by pitching it.
            auto foot=segment(side+"Foot",side+"ToeBase",true);
            auto needs=[&](const Alignment& a,const Alignment& b){
                return a.valid&&b.valid&&std::min(a.cosine,b.cosine)<close;
            };
            for(auto& [key,i]:keys){
                if(!key.starts_with(side))continue;
                auto name=key.substr(side.size());
                // All members of a segment inherit the same rest rotation.
                // Independent finger corrections would change the authored grip.
                if(needs(upper,lower)){
                    if(name=="Arm"||name=="Arm_Roll_H"||name.starts_with("ArmSleeve"))
                        nativeRest[i]=upper.turn;
                    if(name=="ForeArm"||name=="ForeArm_Roll_H"||name.starts_with("ForeArmSleeve")||
                       name.starts_with("Hand"))nativeRest[i]=lower.turn;
                }
                if(needs(thigh,shin)){
                    if(name=="UpLeg"||name=="UpLeg_H"||name=="UpLeg_Roll_H")nativeRest[i]=thigh.turn;
                    if(name=="Leg"||name=="Leg_H"||name=="Leg_Roll_H")nativeRest[i]=shin.turn;
                }
                if(foot.valid&&foot.cosine<close&&(name=="Foot"||name=="ToeBase"))
                    nativeRest[i]=foot.turn;
            }
        }
    }
    std::vector<M> evaluate(const std::vector<M>& carrier,Input input=Input::Source,
                            std::array<float,2> weights={},const M* handle=nullptr)const{
        if(carrier.size()!=native.size())throw std::runtime_error("PMX carrier changed");
        std::vector<M> skin(pivots.size()),local(pivots.size());
        evaluatePose(carrier,input,skin,local,{});
        if(input==Input::Native&&(weights[0]>0||weights[1]>0)){
            auto correction=grip.solve(skin,carrier,pivots,carrierPivots,displayScale,weights);
            if(!correction.empty())evaluatePose(carrier,input,skin,local,correction);
            if(handle&&!correction.empty())for(int i=0;i<4;++i){
                if(!grip.contact(correction,skin,pivots,*handle,weights,i==0)){
                    if(i==0)continue;
                    break;
                }
                evaluatePose(carrier,input,skin,local,correction);
            }
        }
        return skin;
    }
    void evaluatePose(const std::vector<M>& carrier,Input input,std::vector<M>& skin,
                      std::vector<M>& local,const std::vector<M>& correction)const{
        for(auto i:order){
            int p=parents[i];
            const M& parent=p<0?eye:skin[p];
            auto pr=rotation(parent);
            auto r=pr;
            V shift{};
            if(i<int(native.size())){
                r=rotation(carrier[i]);
                // R_game * Q_bind maps each original lever onto the game
                // direction without translating a joint or changing its length.
                // Keep the carrier unmodified for secondary displacement below.
                if(input==Input::Native&&!nativeRest.empty()&&nativeRest[i]!=eye)
                    r=C::compose(r,nativeRest[i]);
                if(!correction.empty()&&correction[i]!=eye)r=C::compose(correction[i],r);
                local[i]=relative(pr,r);
                if(i==hips){
                    shift=C::sub(C::point(carrier[i],carrierPivots[i]),carrierPivots[i]);
                    // An authored metre of travel must remain a metre when a
                    // larger or smaller model is displayed at carrier height.
                    if(input==Input::Native&&displayScale!=1)shift=C::mul(shift,1.f/displayScale);
                    std::copy(shift.begin(),shift.end(),local[i].begin()+12);
                }else if(secondary[i]&&p>=0&&p<int(native.size())&&carrier[i]!=carrier[p]){
                    // Dynamic bones also translate relative to their anatomical anchor.
                    shift=C::sub(C::point(carrier[i],carrierPivots[i]),C::point(carrier[p],carrierPivots[i]));
                }
            }else{
                auto& g=grants[i];
                local[i]=grantDelta(local.at(g.source),g);
                r=C::compose(pr,rotation(local[i]));
                shift=BdefPose::transform(C::col(local[i],12),pr);
            }
            if(r==pr&&shift==V{}){skin[i]=parent;continue;}
            auto pos=C::add(BdefPose::transform(pivots[i],parent),shift);
            auto t=C::sub(pos,BdefPose::transform(pivots[i],r));
            std::copy(t.begin(),t.end(),r.begin()+12);
            skin[i]=r;
        }
    }
    RigPlan bind(ExternalRig& rig,const TargetRig& target,const NativeSkirtSkin* skirt,
                 const SourceTables& tab,const DisplayRest& rest){
        const int n=int(rig.bones.size());
        if(!native.empty()||n<=0||tab.parents.size()!=size_t(n)||tab.pivots.size()!=size_t(n)||
           tab.grants.size()!=size_t(n)||rest.positions.empty())throw std::runtime_error("PMX source layout");
        std::vector<std::vector<RigMorph>> morphs;
        for(auto& part:rig.parts)morphs.push_back(part.morphs);
        // Keep the carrier matching, swing chains, skirt skin and contact tags.
        // Their fitted coordinates are only used for finding correspondences.
        auto plan=fit(rig,target,skirt);
        plan.pmxSource=true;
        auto sleeveMap=sleeves(rig,tab,target);
        for(auto& [id,name]:sleeveMap){
            if(std::find(plan.targets.begin(),plan.targets.end(),name)!=plan.targets.end())continue;
            if(plan.targets.size()>=509)continue;
            plan.targets.push_back(name);
            plan.bones.push_back(target.at(name));
        }
        native=plan.bones;
        const int count=int(native.size());
        std::map<std::string,int> keys;
        joint.assign(count,-1);
        std::vector<int> mapped(n,-1);
        auto pivot=[&](int k){
            auto v=C::mul(tab.pivots.at(k),rest.unit);
            v[0]*=rig.x;v[2]*=rig.z;
            return v;
        };
        for(int i=0;i<count;++i){
            keys.emplace(plan.targets[i],i);
            secondary.push_back(plan.targets[i].ends_with("_S"));
            carrierPivots.push_back(origin(native[i].bind));
        }
        hips=keys.at("Hips");
        auto index=[&](const std::string& key,int fallback){
            auto it=keys.find(key);
            return it==keys.end()?fallback:it->second;
        };
        for(int k=0;k<n;++k){
            auto& key=rig.bones[k];
            int id=index(key,-1);
            if(id>=0&&humanoid(key)){
                if(tab.grants[k].source>=0&&tab.grants[k].rate!=0)continue;
                mapped[k]=id;
                if(joint[id]<0)joint[id]=k;
            }else if(auto s=sleeveMap.find(k);s!=sleeveMap.end())mapped[k]=index(s->second,-1);
            else if(secondaryBone(key))mapped[k]=plan.pmxMap.at(k);
        }
        parents.assign(count,hips);parents[hips]=-1;
        grants.resize(count);
        pivots.resize(count);
        if(joint[hips]<0)throw std::runtime_error("PMX missing hip pivot");
        for(int i=0;i<count;++i){
            auto& name=plan.targets[i];
            if(joint[i]>=0){
                pivots[i]=pivot(joint[i]);
                if(i==hips)continue;
                for(int k=tab.parents[joint[i]];k>=0;k=tab.parents[k]){
                    if(mapped[k]>=0&&mapped[k]!=i&&humanoid(rig.bones[k])){
                        parents[i]=mapped[k];break;
                    }
                }
            }else if(name.find("Hair")!=name.npos||name.find("Ear")!=name.npos)parents[i]=index("Head",hips);
            else if(name.find("Bust")!=name.npos)parents[i]=index("Spine2",index("Spine1",hips));
            else if(secondary[i]&&name.find("ArmSleeve")!=name.npos)
                parents[i]=index(name.substr(0,name.find("Sleeve")),hips);
            else if(name.ends_with("_Roll_H"))parents[i]=index(name.substr(0,name.size()-7),hips);
            else if(name=="Spine2")parents[i]=index("Spine1",index("Spine",hips));
            else if(name=="Spine1")parents[i]=index("Spine",hips);
        }
        for(int i=0;i<count;++i)if(joint[i]<0){
            int p=parents[i];
            while(p>=0&&joint[p]<0)p=parents[p];
            if(p<0)throw std::runtime_error("Missing PMX anchor");
            pivots[i]=C::add(pivots[p],C::sub(carrierPivots[i],carrierPivots[p]));
        }
        // Resolve helpers by numeric parent/grant edges. A weighted helper
        // with its own local grant must not collapse to its anatomical parent.
        std::vector<bool> busy(n);
        std::function<int(int)> resolve=[&](int k)->int{
            if(k<0)return -1;
            if(mapped.at(k)>=0)return mapped[k];
            if(busy[k])throw std::runtime_error("Cyclic PMX grant");
            busy[k]=true;
            int parent=resolve(tab.parents[k]);
            auto g=tab.grants[k];
            int source=-1;
            // The local delta of an unanimated helper (e.g. a binocular
            // controller) is identity even when it inherits a moving head.
            if(g.source>=0&&g.source<n&&g.rate!=0&&
               (humanoid(rig.bones[g.source])||tab.grants[g.source].source>=0))
                source=resolve(g.source);
            if(source>=0){
                int id=int(pivots.size());
                if(id>=509)throw std::runtime_error("PMX grant palette too large");
                g.source=source;grants.push_back(g);parents.push_back(parent);
                pivots.push_back(pivot(k));plan.bones.push_back({});
                plan.targets.push_back("PmxGrant_"+std::to_string(k));
                mapped[k]=id;
            }else mapped[k]=parent>=0?parent:plan.pmxMap.at(k);
            busy[k]=false;
            return mapped[k];
        };
        std::vector<std::pair<size_t,size_t>> panels;
        plan.weightedTargets.clear();
        for(size_t i=0;i<rig.parts.size();++i){
            auto& part=rig.parts[i];
            part.shoulderContact.clear();
            part.morphs=std::move(morphs.at(i));
            for(auto& shape:part.morphs)for(auto& v:shape.delta){v[0]*=rig.x;v[2]*=rig.z;}
            for(size_t j=0;j<part.skin.size();++j){
                auto& w=part.skin[j];
                bool panel=plan.panels.count(part.vertices[j])!=0;
                if(panel)panels.emplace_back(i,j);
                bool swing=false;
                for(int k=0;k<4;++k)if(w.weight[k]>0&&secondary.at(w.index[k]))swing=true;
                if(i<tab.sourceIndices.size()&&!swing&&!panel){
                    auto src=tab.weights.at(tab.sourceIndices[i].at(j));
                    std::map<int,float> sum;
                    for(int k=0;k<4;++k)if(src.weight[k]>0)sum[resolve(src.index[k])]+=src.weight[k];
                    std::vector<std::pair<float,int>> sorted;
                    float total=0;
                    for(auto [id,mass]:sum){sorted.emplace_back(mass,id);total+=mass;}
                    std::sort(sorted.rbegin(),sorted.rend());
                    w={};
                    float used=0;
                    for(int k=0;k<int(sorted.size());++k){
                        w.index[k]=sorted[k].second;
                        w.weight[k]=k+1==int(sorted.size())?std::max(0.f,1.f-used):sorted[k].first/total;
                        used+=w.weight[k];
                    }
                }
                if(swing&&part.pmxHead.size()==part.skin.size()){
                    // A long lock can legitimately span head and torso. Keep
                    // the author's torso mass; release only the extra support
                    // introduced by fitting it to a shorter carrier.
                    float attached=0,support=0;
                    for(int k=0;k<4;++k)if(w.weight[k]>0){
                        auto& key=plan.targets.at(w.index[k]);
                        if(key=="Head"||key.find("Hair")!=key.npos||key.find("Ear")!=key.npos)attached+=w.weight[k];
                        else if(key=="Spine"||key=="Spine1"||key=="Spine2")support+=w.weight[k];
                    }
                    float restore=std::clamp(part.pmxHead[j].mass-attached,0.f,support);
                    for(int k=0;k<4&&restore>0;++k)if(w.weight[k]>0){
                        auto& key=plan.targets.at(w.index[k]);
                        if(key!="Spine"&&key!="Spine1"&&key!="Spine2")continue;
                        auto head=keys.at("Head");
                        if(restore>=w.weight[k]){restore-=w.weight[k];w.index[k]=head;}
                        else for(int h=0;h<4;++h)if(w.weight[h]==0||w.index[h]==head){
                            w.index[h]=head;w.weight[h]+=restore;w.weight[k]-=restore;restore=0;break;
                        }
                    }
                }
                // Contacts use the arm for classifying a sleeve, but the
                // actual collision surface follows its live Swing weights.
                if(!sleeveMap.empty()){
                    auto label=w;
                    bool changed=false;
                    for(int k=0;k<4;++k)if(w.weight[k]>0){
                        int id=w.index[k];
                        if(id<count&&secondary.at(id)&&plan.targets.at(id).find("ArmSleeve")!=std::string::npos){
                            label.index[k]=parents.at(id);
                            changed=true;
                        }
                    }
                    if(changed)part.shoulderContact.emplace(j,label);
                }
                for(int k=0;k<4;++k)if(w.weight[k]>0)++plan.weightedTargets[plan.targets.at(w.index[k])];
            }
        }
        calibrate(keys);
        rest.restore(rig);
        grip.capture(rig,pivots,displayScale);
        plan.panels.clear();
        for(auto [i,j]:panels)plan.panels.emplace(rig.parts[i].vertices[j]);
        std::vector<unsigned char> state(pivots.size());
        std::function<void(int)> visit=[&](int i){
            if(i<0||state[i]==2)return;
            if(state[i])throw std::runtime_error("Cyclic PMX carrier mapping");
            state[i]=1;
            visit(parents[i]);visit(grants[i].source);
            state[i]=2;order.push_back(i);
            plan.bones[i].bind=translation(C::mul(pivots[i],-1));
        };
        for(int i=0;i<int(pivots.size());++i)visit(i);
        return plan;
    }
};
}
