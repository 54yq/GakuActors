#pragma once
#include "ExternalFbx.hpp"
#include <cmath>

namespace GakuActors {
// Distance to the knee/ankle or elbow/wrist is a poor classifier for
// ornaments on the far half of a limb. Only redirect unresolved branches.
// Helpers on the skeleton itself, ambiguous parent names and already
// simulated branches must not be collapsed onto the proximal joint.
struct LimbAttachments {
    // MLTD's untwisted root and half-twist share the same limb. Resolve
    // only a matching source parent after the primary joint fit; choosing
    // the closest joint at mid-thigh can put the panel on the shin.
    static std::string twist(const std::string& name,const std::string& parent,
                             const std::string& segment,const std::map<std::string,RigPoint>& target){
        if(parent.size()<=2||!target.contains(segment))return {};
        bool left=parent.ends_with("_L");
        if(!left&&!parent.ends_with("_R"))return {};
        std::string side=left?"Left":"Right";
        if(segment!=side+"UpLeg"&&segment!=side+"Arm")return {};
        auto stem=parent.substr(0,parent.size()-2),lr=parent.substr(parent.size()-2);
        if(name==stem+"_RT"+lr+"__twist_x0")return segment;
        if(name!=stem+"_MD"+lr+"__twist_x50")return {};
        auto roll=segment+"_Roll_H";
        return target.contains(roll)?roll:segment;
    }
    std::set<std::string> blocked,coveredWrists;
    // Some outfits have a complete but unweighted hand skeleton inside a
    // long sleeve. Preserve the existing wrist driver only for branches
    // that surround the knuckle and extend past the distal finger joint.
    // Coordinates here are the source T-pose, before the carrier fit.
    void findCoveredWrists(const ExternalRig& rig,const std::vector<size_t>& usage,const auto& role){
        if(usage.size()!=rig.bones.size()||rig.origins.size()!=rig.bones.size())return;
        for(const std::string side:{"Left","Right"}){
            const auto hand=side+"Hand";
            const size_t end=rig.bones.size();
            size_t wrist=end,knuckle=end,tip=end;
            bool weighted=false;
            for(size_t i=0;i<end;++i){
                auto key=role(rig.bones[i]);
                if(!key.starts_with(hand))continue;
                if(usage[i]){weighted=true;break;}
                if(key==hand)wrist=i;
                if(key==hand+"Middle1")knuckle=i;
                if(key==hand+"Middle3")tip=i;
            }
            if(weighted||wrist==end||knuckle==end||tip==end)continue;
            const auto& a=rig.origins[wrist];
            const auto& b=rig.origins[knuckle];
            const float span=rig.origins[tip][0]-a[0];
            if(std::abs(span)<1.e-5f)continue;
            const float joint=(b[0]-a[0])/span;
            if(!(joint>0&&joint<1))continue;
            struct Coverage {
                bool candidate{},proximal{},distal{},above{},below{},front{},back{};
                bool covers()const{return proximal&&distal&&above&&below&&front&&back;}
            };
            std::vector<Coverage> shapes(end);
            for(size_t i=0;i<end&&i<rig.parents.size();++i)
                if(usage[i]&&role(rig.parents[i])==side+"ForeArm")shapes[i].candidate=true;
            for(const auto& part:rig.parts)for(size_t j=0;j<part.skin.size();++j){
                const auto& skin=part.skin[j];
                if(skin.weight[0]<=0)continue;
                auto& bounds=shapes.at(skin.index[0]);
                if(!bounds.candidate)continue;
                const auto& p=part.vertices.at(j);
                const float t=(p[0]-a[0])/span;
                if(t>=1)bounds.distal=true;
                if(t<0||t>1)continue;
                if(t<joint)bounds.proximal=true;
                if(p[1]<b[1])bounds.below=true;
                if(p[1]>b[1])bounds.above=true;
                if(p[2]<b[2])bounds.back=true;
                if(p[2]>b[2])bounds.front=true;
            }
            for(size_t i=0;i<end;++i)if(shapes[i].covers())coveredWrists.insert(rig.bones[i]);
        }
    }
    LimbAttachments(const ExternalRig& rig,const std::map<std::string,size_t>& index,
                    const std::map<std::string,RigPoint>& target,const auto& role,
                    const std::vector<size_t>& usage={}){
        if(rig.profile=="PMX")return;
        findCoveredWrists(rig,usage,role);
        for(size_t i=0;i<rig.parents.size()&&i<rig.bones.size();++i){
            const auto& name=rig.bones[i];
            auto it=index.find(name);
            if(it!=index.end()&&it->second!=i&&it->second<rig.parents.size()&&
               rig.parents[it->second]!=rig.parents[i])blocked.insert(name);
            if(!target.contains(role(name)))continue;
            size_t j=i;
            for(int d=0;d<32&&j<rig.parents.size();++d){
                const auto& p=rig.parents[j];
                if(p.empty()||target.contains(role(p)))break;
                blocked.insert(p);
                auto parent=index.find(p);
                if(parent==index.end()||parent->second==j)break;
                j=parent->second;
            }
        }
    }
    std::string anchor(const ExternalRig& rig,size_t i,const std::map<std::string,size_t>& index,
                       const std::map<std::string,RigPoint>& target,const auto& role,
                       const auto& simulated,const std::string& fallback)const{
        if(rig.profile=="PMX")return {};
        for(int d=0;d<32&&i<rig.parents.size()&&i<rig.bones.size();++d){
            const auto& name=rig.bones[i];
            // A weighted offset for the next joint is not a hanging
            // decoration, even when it has no children (knee, ankle).
            if(blocked.contains(name)||name.find("__rot_")!=name.npos||
               name.find("__twist_")!=name.npos)break;
            const auto& parent=rig.parents[i];
            if(parent.empty()||simulated.contains(parent))break;
            auto bone=role(parent);
            if(target.contains(bone)){
                // Keep an existing same-segment fallback. The decoration
                // follows the limb, without a second independent twist.
                if(bone.ends_with("_Roll_H"))bone.resize(bone.size()-7);
                if(!target.contains(bone)||bone==fallback)break;
                if(coveredWrists.contains(name)&&
                   ((bone=="LeftForeArm"&&fallback=="LeftHand")||
                    (bone=="RightForeArm"&&fallback=="RightHand")))break;
                for(auto segment:{"LeftUpLeg","RightUpLeg","LeftLeg","RightLeg",
                               "LeftArm","RightArm","LeftForeArm","RightForeArm"})
                    if(bone==segment)return bone;
                break;
            }
            auto it=index.find(parent);
            if(it==index.end()||it->second==i)break;
            i=it->second;
        }
        return {};
    }
};

// A long unrecognised decoration can start at the upper back and end at
// a knee. Resolve the first mapped source ancestor before trying proximity.
// An intervening limb or a simulated joint must keep its own descendants.
inline std::string TorsoDecorationBinding(const ExternalRig& rig,size_t i,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target,
        const auto& role){
    if(rig.profile=="PMX")return {};
    for(int depth=0;depth<32&&i<rig.parents.size();++depth){
        const auto& parent=rig.parents[i];
        if(parent.empty())break;
        auto name=role(parent);
        if(target.contains(name)){
            if(name=="Spine2"||name=="Spine1"||name=="Spine")return name;
            break;
        }
        auto it=index.find(parent);
        if(it==index.end()||it->second==i)break;
        i=it->second;
    }
    return {};
}

// Detached head accessories can hang over the shoulder. Where a strip
// crosses the neck line, never let a nearby rotating arm pull a single
// link away from the head and chest. A real limb parent takes precedence.
inline std::string DetachedCollarBinding(const ExternalRig& rig,size_t i,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target,
        const auto& role,const auto& fit){
    if(rig.profile=="PMX"||i>=rig.origins.size()||!target.contains("Head")||
       !target.contains("Neck")||!target.contains("LeftArm"))return {};
    auto p=fit(rig.origins[i]),neck=target.at("Neck"),head=target.at("Head");
    float span=std::abs(target.at("LeftArm")[0]-neck[0]);
    if(span<.04f||p[1]>=neck[1]||p[1]<neck[1]-2.f*span||
       std::hypot(p[0]-neck[0],p[2]-neck[2])>1.7f*span)return {};
    for(int d=0;d<32&&i<rig.parents.size()&&i<rig.origins.size();++d){
        const auto& parent=rig.parents[i];
        if(parent.empty()){
            auto root=fit(rig.origins[i]);
            if(d>=2&&root[1]>=neck[1]&&std::abs(root[1]-head[1])<span&&
               std::hypot(root[0]-head[0],root[2]-head[2])<.6f*span)return "Neck";
            break;
        }
        if(target.contains(role(parent)))break;
        auto it=index.find(parent);
        if(it==index.end()||it->second==i)break;
        i=it->second;
    }
    return {};
}

// A separate accessory armature can have no exported parent. Accept a
// hanging chain only when its first pivot is close to the waist and its
// descendants have no mapped skeletal joint. A thigh or knee helper with
// an explicit limb parent must never take this path.
inline std::string DetachedWaistBinding(const ExternalRig& rig,size_t i,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target,
        const auto& role,const auto& fit){
    if(rig.profile=="PMX"||!target.contains("Hips")||i>=rig.origins.size())return {};
    auto tip=fit(rig.origins[i]),hip=target.at("Hips");
    for(int depth=0;depth<32&&i<rig.parents.size()&&i<rig.origins.size();++depth){
        const auto& parent=rig.parents[i];
        if(parent.empty()){
            if(depth==0)return {};
            const auto root=fit(rig.origins[i]);
            if(root[1]<hip[1]-.045f||root[1]>hip[1]+.16f||tip[1]>root[1]-.06f||
               std::hypot(root[0]-hip[0],root[2]-hip[2])>.14f)return {};
            std::string side=root[0]<hip[0]?"Left":"Right";
            auto cloth=side+(root[2]<hip[2]?"Back":"Front")+"Cloth1_S";
            return target.contains(cloth)?cloth:"Hips";
        }
        if(target.contains(role(parent)))break;
        auto it=index.find(parent);
        if(it==index.end()||it->second==i)break;
        i=it->second;
    }
    return {};
}

inline bool ExternalPanelName(const std::string& lower,bool legacySkart){
    // Older wardrobe exports also use Skart for authored skirt chains.
    return lower.find("skirt")!=lower.npos||lower.find("apron")!=lower.npos||(legacySkart&&lower.starts_with("skart_"));
}

// SCSP cuff bows can sit above the neck in the bind pose. Keep the entire
// chain on its authored forearm instead of classifying each tip by height.
inline std::string ForearmBowBinding(const ExternalRig& rig,size_t i,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target){
    if(rig.profile!="SCSP"||i>=rig.bones.size())return {};
    for(std::string side:{"Left","Right"}){
        const std::string prefix=side=="Left"?"ForeArm_Bow_L_":"ForeArm_Bow_R_";
        if(!rig.bones[i].starts_with(prefix))continue;
        auto arm=side+"ForeArm";
        for(int depth=0;depth<32&&i<rig.parents.size();++depth){
            const auto& parent=rig.parents[i];
            if(parent==arm+"_rot"&&target.contains(arm+"_Roll_H"))return arm+"_Roll_H";
            if(parent==arm||parent==arm+"_rot")return target.contains(arm)?arm:"";
            if(!parent.starts_with(prefix))break;
            auto it=index.find(parent);
            if(it==index.end()||it->second==i)break;
            i=it->second;
        }
        break;
    }
    return {};
}

// A waist streamer may reach a shin. Its distal pivots must not switch
// leg at the knee or pick a different carrier when the cloth crosses the
// midline. Locate the belt attachment once per source chain, including
// unweighted parents. Only the matching native Cloth drives its motion.
inline std::string WaistStreamerBinding(const ExternalRig& rig,size_t i,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target,
        const auto& fit){
    if(rig.profile!="SCSP"||!target.contains("Hips"))return {};
    for(int depth=0;depth<32&&i<rig.parents.size();++depth){
        const auto& parent=rig.parents[i];
        // The terminal weighted pivot need not use the same prefix.
        if(!rig.bones.at(i).starts_with("Streamer_")&&(depth||!parent.starts_with("Streamer_")))break;
        if(parent=="Hips"){
            auto root=fit(rig.origins.at(i));
            auto hip=target.at("Hips");
            std::string side=root[0]<hip[0]?"Left":"Right";
            auto cloth=side+(root[2]<hip[2]?"Back":"Front")+"Cloth1_S";
            return target.contains(cloth)?cloth:"Hips";
        }
        auto it=index.find(parent);
        if(it==index.end()||it->second==i)break;
        i=it->second;
    }
    return {};
}

// An unresolved ornament can end next to the knee even though its first
// pivot belongs to the belt. A nearest-leg fallback would turn the mesh
// into part of the moving leg hull. Keep authored limb parents unchanged.
inline std::string WaistOrnamentBinding(const ExternalRig& rig,size_t i,
        const std::map<std::string,size_t>& index,const std::map<std::string,RigPoint>& target,
        const auto& fit){
    if(rig.profile!="SCSP"||!target.contains("Hips")||i>=rig.origins.size())return {};
    auto tip=fit(rig.origins.at(i));
    for(int step=0;step<32&&i<rig.parents.size();++step){
        const auto& label=rig.bones.at(i);
        if(!label.starts_with("Bow_")&&!label.starts_with("Spine_Bow_")&&
           !label.starts_with("Hips_Bow_")&&!label.starts_with("Belt_")&&!label.starts_with("Chain_")&&
           !label.starts_with("Key_")&&!label.starts_with("Bag_"))return {};
        const auto& parent=rig.parents[i];
        if(parent=="Hips"){
            auto root=fit(rig.origins.at(i));auto hip=target.at("Hips");
            std::string side=root[0]<hip[0]?"Left":"Right";
            auto slot=side+(root[2]<hip[2]?"Back":"Front")+"Cloth1_S";
            if(!step)return "Hips";
            if(target.contains(slot))return slot;
            auto prefix=side+(root[2]<hip[2]?"Back":"Front");
            std::string driver="Hips";
            float minDistance=.28f*.28f;
            for(const auto& [name,pos]:target){
                if(!name.starts_with(prefix)||!name.ends_with("_S"))continue;
                if(name.find("Jacket")==name.npos&&name.find("Skirt")==name.npos)continue;
                if(pos[1]>root[1])continue;
                float d=0;for(int j=0;j<3;++j)d+=(tip[j]-pos[j])*(tip[j]-pos[j]);
                if(d<minDistance){minDistance=d;driver=name;}
            }
            return driver;
        }
        auto it=index.find(parent);
        if(it==index.end()||it->second==i)break;
        i=it->second;
    }
    return {};
}
}
