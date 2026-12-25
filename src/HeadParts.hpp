#pragma once
#include "Outfit.hpp"

namespace GakuActors::HeadParts {
constexpr int Face=64,Hair=128,Slots=Face|Hair;

inline int role(const ExternalPart& p){
    if(p.attachment!=ExternalPart::Attachment::None||p.skin.empty()||
       p.vertices.size()!=p.skin.size()||p.uv.size()!=p.vertices.size()||
       p.normals.size()!=p.vertices.size()||p.triangles.empty())return 0;
    auto name=Wearables::lower(p.meshName);
    auto tex=p.texture.stem().u8string();
    auto t=Wearables::lower(std::string(tex.begin(),tex.end()));
    if(t.starts_with("acce_")||t.starts_with("dress_")||t.find("bodyskin")!=t.npos)return 0;
    if(t.find("_hair_")!=t.npos||name=="hair"||name=="m_hair"||
       name.starts_with("fronthair")||name.starts_with("sidehair")||name.starts_with("backhair")||
       name.starts_with("backlonghair"))return Hair;
    if(name=="face"||name=="m_face"||name=="faceline"||name=="mouthline"||
       name=="tongue"||name=="teeth"||name=="mouth_inner"||name=="eyes"||
       name.starts_with("eyelash")||name.starts_with("eyebrow")||name.starts_with("eyesclera")||
       name.starts_with("iris")||name=="m_mayu")return Face;
    return 0;
}
inline int available(const ExternalRig& rig){
    bool skin=false,eyes=false,hair=false;
    for(auto& p:rig.parts){
        auto n=Wearables::lower(p.meshName);
        int slot=role(p);
        if(slot==Hair)hair=true;
        if(slot==Face){
            skin|=n=="face"||n=="m_face";
            eyes|=n=="eyes"||n.starts_with("eyesclera")||n.starts_with("iris");
        }
    }
    return (skin&&eyes?Face:0)|(hair?Hair:0);
}
inline std::filesystem::path source(const std::filesystem::path& folder,const std::string& id){
    if(id.empty()||id.size()>64||id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=id.npos)
        throw std::runtime_error("Invalid head card");
    auto meta=NeckFit::read(folder/(id+".json"));
    auto file=std::filesystem::u8path(meta.at("source").get<std::string>());
    if(!file.is_absolute()||file.native().starts_with(L"\\\\")||_wcsicmp(file.extension().c_str(),L".fbx"))
        throw std::runtime_error("Local FBX head required");
    return file;
}
// The same slot order is used in the desktop command and the preview worker.
using Accessories=std::array<std::string,4>;
inline int baseMask(int mask,const std::string& base,const Accessories& cards){
    for(int i=0;i<4;i++)if(!cards[i].empty()&&cards[i]!=base)mask&=~(1<<i);
    return mask;
}
inline void appendAccessories(ExternalRig& rig,RigPlan& plan,const TargetRig& target,
        const std::filesystem::path& folder,const std::string& base,int mask,const Accessories& cards){
    std::map<std::string,int> groups;
    for(int i=0;i<4;i++)if((mask&(1<<i))&&!cards[i].empty()&&cards[i]!=base)
        groups[cards[i]]|=1<<i;
    if(groups.empty())return;
    auto head=std::find(plan.targets.begin(),plan.targets.end(),"Head");
    if(head==plan.targets.end())throw std::runtime_error("Missing accessory head");
    for(auto& [id,bits]:groups){
        auto file=source(folder,id);
        auto donor=ReadExternalRig(file);
        if(bits&Wearables::Facewear)Wearables::prepareFace(donor,file,false);
        std::vector<int> slots;
        for(auto& p:donor.parts)slots.push_back(Wearables::classify(donor,p));
        auto fit=FitExternalRig(donor,target);
        Wearables::retain(donor,fit,bits,slots);
        for(auto& p:donor.parts){
            for(auto& w:p.skin)w.index[0]=int(head-plan.targets.begin());
            plan.vertices+=p.vertices.size();
            plan.weightedTargets["Head"]+=p.vertices.size();
            rig.parts.push_back(std::move(p));
        }
    }
}
// Fit each donor on its own skeleton first. A hair chain's local index
// cannot be copied into the face or costume's palette.
inline NeckFit::Result append(ExternalRig& rig,RigPlan& plan,const TargetRig& target,
        const std::filesystem::path& folder,const std::string& face,const std::string& hair,
        int mask,NeckFit::Ring opening,NeckFit::Result* bodySeam=nullptr){
    NeckFit::Result seam;
    float lift=0;
    auto add=[&](const std::string& id,int slots){
        auto donor=ReadExternalRig(source(folder,id));
        if((available(donor)&slots)!=slots)throw std::runtime_error("Incomplete head sections");
        auto original=FitExternalRig(donor,target);
        auto center=NeckFit::pivot(target.at("Head").bind);
        // Forehead clearance for a native face. Use the two corresponding
        // throat and rear landmarks instead of an actor-specific translation.
        float forward=0;
        if(!(mask&Face)&&!opening.empty()){
            for(auto& part:donor.parts)if(role(part)==Face){
                auto rim=NeckFit::boundary(part,center,&original);
                if(rim.empty())continue;
                auto peak=[](const auto& r){
                    float h=r.front().pos[1];for(auto& p:r)h=std::max(h,p.pos[1]);return h;
                };
                lift=std::clamp(peak(opening)-peak(rim),-.012f,.015f);
                forward=std::clamp((opening.front().pos[2]-rim.front().pos[2])*1.8f,-.012f,.022f);
                break;
            }
        }
        std::erase_if(donor.parts,[&](auto& p){return !(role(p)&slots);});
        if(slots&Face){
            auto part=std::find_if(donor.parts.begin(),donor.parts.end(),[](auto& p){
                auto name=Wearables::lower(p.meshName);return name=="face"||name=="m_face";
            });
            if(part==donor.parts.end())throw std::runtime_error("Missing face");
            // If the selected head already fits the original costume,
            // preserve both surfaces, including their authored normals.
            if(bodySeam){
                auto natural=NeckFit::boundary(*part,center,&original);
                if(!natural.empty())for(auto& body:rig.parts){
                    auto label=Wearables::lower(body.meshName);
                    if(!label.starts_with("bodyskin")&&label!="body"&&label!="m_body")continue;
                    auto rim=NeckFit::boundary(body,center,&plan);
                    if(!rim.empty()&&NeckFit::separation(natural,rim)<=.0002f){
                        opening=std::move(natural);break;
                    }
                }
                *bodySeam=NeckFit::join(rig,plan,target,opening);
                if(!bodySeam->applied()&&bodySeam->status!="intact")
                    throw std::runtime_error("External body does not match face contour");
            }
            if(opening.empty())throw std::runtime_error("Missing native neck contour");
            auto name=part->meshName;
            part->meshName="body";
            // Try the unmodified bind first. Short jaw lines can fold over
            // the opening. Move all facial features and hair together by the
            // smallest stable offset, never weakening the orientation check.
            const auto rest=part->vertices;
            for(int step=0;step<=9;step++){
                lift=step*.002f;
                for(size_t j=0;j<rest.size();j++)part->vertices[j][1]=rest[j][1]+lift;
                for(float width:{.012f,.020f,.028f,.039f,.055f,.001f}){
                    seam=NeckFit::attempt(donor,original,target,opening,width,false);
                    if(seam.applied()||seam.status=="intact")break;
                }
                if(seam.applied()||seam.status=="intact")break;
                if(seam.status!="unsafe")break;
            }
            part->meshName=name;
            if(!seam.applied()&&seam.status!="intact")throw std::runtime_error("Unsafe external face opening");
        }
        std::vector<int> indices(original.targets.size(),-1);
        for(auto& part:donor.parts){
            auto label=Wearables::lower(part.meshName);
            if(lift&&label!="face"&&label!="m_face")
                for(auto& v:part.vertices)v[1]+=lift;
            if(forward)for(auto& v:part.vertices){
                // Leave long rear locks clear of the back and shoulders.
                float u=std::clamp((v[2]-center[2]+.018f)/.09f,0.f,1.f);
                v[2]+=forward*u*u*(3-2*u);
            }
            for(auto& v:part.vertices)if(!(NeckFit::len(NeckFit::sub(v,center))<1.65f))
                throw std::runtime_error("Invalid head geometry");
            auto remap=[&](RigWeight& w,bool record){
                for(int j=0;j<4;j++)if(w.weight[j]>0){
                    auto& i=w.index[j];int& mapped=indices.at(i);
                    auto& key=original.targets.at(i);
                    if(mapped<0){
                        auto found=std::find(plan.targets.begin(),plan.targets.end(),key);
                        mapped=int(found-plan.targets.begin());
                        if(found==plan.targets.end()){
                            plan.targets.push_back(key);plan.bones.push_back(original.bones.at(i));
                        }
                    }
                    i=mapped;
                    if(record)++plan.weightedTargets[key];
                }
            };
            for(auto& w:part.skin)remap(w,true);
            for(auto& [i,w]:part.shoulderContact)remap(w,false);
            plan.vertices+=part.vertices.size();plan.morphs+=part.morphs.size();
            rig.parts.push_back(std::move(part));
        }
        for(auto& [from,to]:original.secondary)if(plan.weightedTargets.count(to)&&to.find("Hair")!=to.npos)
            plan.secondary[from]=to;
    };
    if((mask&Slots)==Slots&&face==hair)add(face,Slots);
    else{
        if(mask&Face)add(face,Face);
        if(mask&Hair)add(hair,Hair);
    }
    return seam;
}
inline void retainBase(ExternalRig& rig,RigPlan& plan,int mask,const std::vector<int>& slots){
    if(mask&15)Wearables::retain(rig,plan,mask&15,slots);
    else{
        rig.parts.clear();plan.vertices=plan.morphs=0;
        plan.panels.clear();plan.secondary.clear();plan.nativeSkirt.clear();plan.weightedTargets.clear();
    }
}
inline bool hide(int mask,bool face,bool hair,bool body){
    if(body||(!face&&!hair))return false;
    if(face&&!(mask&Face))return false;
    if(hair&&!(mask&Hair))return false;
    return true;
}
}
