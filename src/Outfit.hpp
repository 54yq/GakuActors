#pragma once
#include "Wearables.hpp"
#include "NeckFit.hpp"

namespace GakuActors::Outfit {
constexpr int Body=16;
// A carrier without skirt chains can leave translucent overlays rigid at
// Hips. Only supply a partial leg drive to original skirt vertices in the
// forward thigh sweep. Preserve the waist, rear panels and all Swing weights.
inline size_t supportPanels(ExternalRig& rig,RigPlan& plan,const TargetRig& target){
    if(!plan.nativeSkirt.empty()||plan.panels.empty())return 0;
    for(auto& name:plan.targets)if(name.find("Skirt")!=name.npos&&name.ends_with("_S"))return 0;
    auto index=[&](std::string name){
        auto it=std::find(plan.targets.begin(),plan.targets.end(),name);
        return it==plan.targets.end()?-1:int(it-plan.targets.begin());
    };
    int l=index("LeftUpLeg"),r=index("RightUpLeg");
    if(l<0||r<0||!target.count("LeftUpLeg")||!target.count("RightUpLeg"))return 0;
    auto left=NeckFit::pivot(target.at("LeftUpLeg").bind),right=NeckFit::pivot(target.at("RightUpLeg").bind);
    float mid=(left[0]+right[0])*.5f,unit=std::abs(left[0]-mid);
    if(!(unit>.025f&&unit<.2f))return 0;
    auto smooth=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);};
    // Only intervene if a rigid panel actually enters the thigh envelope
    // on a moderate forward step. Scale the probe by the carrier's hip span.
    bool risk=false;
    for(const auto& p:plan.panels){
        auto h=(p[0]-mid)*(left[0]-mid)>0?left:right;
        float x=(p[0]-h[0])/unit,y=(h[1]-p[1])/unit,z=(p[2]-h[2])/unit;
        if(y>1.f&&y<4.f&&z>.75f&&std::hypot(x,.766044f*z-.642788f*y)<.42f){
            risk=true;break;
        }
    }
    if(!risk)return 0;
    size_t count=0;
    for(auto& part:rig.parts)for(size_t j=0;j<part.skin.size();j++){
        auto& w=part.skin[j];auto& p=part.vertices[j];
        if(w.weight[0]!=1||plan.targets.at(w.index[0])!="Hips"||!plan.panels.contains(p))continue;
        bool side=(p[0]-mid)*(left[0]-mid)>0;
        auto h=side?left:right;int id=side?l:r;
        float x=std::abs(p[0]-h[0])/unit,y=(h[1]-p[1])/unit,z=(p[2]-h[2])/unit;
        float gain=.57f*smooth((y-.35f)/1.4f)*smooth((5.2f-y)/1.6f)*
            smooth(std::abs(p[0]-mid)/(.8f*unit))*smooth((1.5f-x)/.95f)*
            smooth(z/1.4f)*smooth((1.65f*y-z)/1.5f);
        if(gain<.001f)continue;
        w.weight[0]=1-gain;w.index[1]=id;w.weight[1]=gain;
        ++plan.weightedTargets[plan.targets[id]];++count;
    }
    return count;
}



// Both kinds of attachment keep the native head. The GPU surface bundle
// depends on the donor hairstyle even when only its eye pass is enabled.
template<class Entry>
inline void configureAttachment(Entry& entry,int mask){
    if(!mask)return; // Whole models retain their original rendering profile.
    for(auto key:{"liveFace","irisTrack","hairSurface","sourceEyeReflection","liveSurfaceGpu","liveEyeGpu"})
        entry[key]=false;
    entry["eyeFollow"]=0;
    entry["throatNormal"]=0.f;
    if(!(mask&Body)){
        entry["nativeSkirt"]=false;
        entry["dynamicSkirt"]=false;
        entry["neckResponse"]=-1;
    }
}

inline bool bodyPart(const ExternalRig& rig,const ExternalPart& part){
    using Wearables::lower;
    auto name=lower(part.meshName);
    auto tex=part.texture.stem().u8string();
    auto t=lower(std::string(tex.begin(),tex.end()));
    if(part.attachment!=ExternalPart::Attachment::None||part.skin.empty()||
       part.skin.size()!=part.vertices.size()||part.triangles.empty())return false;
    if(rig.profile=="SCSP")return t.starts_with("dress_")||t.find("_bodyskin_")!=t.npos;
    if(rig.profile=="MLTD")return name=="body"&&t.starts_with("cb_");
    if(rig.profile=="UMA")return (name=="m_body"||name.starts_with("m_body_prop"))&&t.starts_with("tex_bdy");
    if(rig.profile=="CGSS")return name=="m_body"&&t.starts_with("tx_body");
    return false;
}
inline std::vector<int> sections(const ExternalRig& rig){
    std::vector<int> slots;
    for(auto& part:rig.parts){
        auto slot=Wearables::classify(rig,part);
        slots.push_back(slot?slot:bodyPart(rig,part)?Body:0);
    }
    return slots;
}
// Require an independently skinned body. A dress, hat or merged head-and-body
// mesh must never cause the native body renderer to disappear.
inline bool complete(const ExternalRig& rig,const RigPlan& plan,const std::vector<int>& slots){
    if(slots.size()!=rig.parts.size())return false;
    // A neck seam may share the head bone. In that case require a
    // separate head section before accepting the replacement.
    bool separateHead=false;
    for(size_t i=0;i<slots.size()&&!separateHead;++i)if(!slots[i]){
        for(auto& w:rig.parts[i].skin){
            if(w.weight[0]>.5f&&plan.targets.at(w.index[0])=="Head"){separateHead=true;break;}
        }
    }
    std::set<std::string> bound;
    for(size_t i=0;i<slots.size();++i)if(slots[i]==Body){
        for(auto& w:rig.parts[i].skin)for(int j=0;j<4;++j)if(w.weight[j]>.05f){
            auto& key=plan.targets.at(w.index[j]);
            if(key.find("Hair")!=key.npos||key.find("Eye")!=key.npos)return false;
            bound.insert(key);
        }
    }
    if(bound.count("Head")&&!separateHead)return false;
    for(auto key:{"Neck","Hips","LeftArm","RightArm","LeftLeg","RightLeg","LeftFoot","RightFoot"})
        if(!bound.count(key))return false;
    return true;
}
inline std::vector<int> retain(ExternalRig& rig,RigPlan& plan,int mask,const std::vector<int>& slots){
    if(!(mask&Body)||!complete(rig,plan,slots))throw std::runtime_error("Incomplete body binding");
    auto head=std::find(plan.targets.begin(),plan.targets.end(),"Head");
    if(head==plan.targets.end())throw std::runtime_error("Missing native head");
    std::vector<ExternalPart> kept;
    std::vector<int> roles;
    int actual=0;
    plan.vertices=plan.morphs=0;
    plan.weightedTargets.clear();
    for(size_t i=0;i<slots.size();++i)if(slots[i]&mask){
        auto& p=rig.parts[i];
        if(slots[i]!=Body){
            for(auto& w:p.skin){w={};w.index[0]=int(head-plan.targets.begin());w.weight[0]=1;}
            p.morphs.clear();
        }
        for(auto& w:p.skin)for(int j=0;j<4;++j)if(w.weight[j]>0)
            ++plan.weightedTargets[plan.targets.at(w.index[j])];
        plan.vertices+=p.vertices.size();
        plan.morphs+=p.morphs.size();
        kept.push_back(std::move(p));roles.push_back(slots[i]);
        actual|=slots[i];
    }
    if(actual!=mask)throw std::runtime_error("Missing outfit sections");
    rig.parts=std::move(kept);
    std::erase_if(plan.secondary,[&](const auto& kv){return !plan.weightedTargets.count(kv.second);});
    return roles;
}
inline bool nativeBody(const std::string& mesh,bool bodyMaterial,bool headMaterial){
    return bodyMaterial&&!headMaterial&&(mesh=="Geo_Body"||mesh.starts_with("Geo_Body_")||
        mesh.starts_with("Geo_Body (")||mesh.starts_with("Geo_Body("));
}
}
