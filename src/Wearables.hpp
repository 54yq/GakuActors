#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cctype>
namespace GakuActors {
namespace Wearables {
enum Slot { Headwear=1, Glasses=2, Earrings=4, Facewear=8 };
inline std::string lower(std::string s){
    for(auto& c:s)c=char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// Operate on complete FBX material sections only. A generic transparent
// section is eligible only with its own accessory texture and matching skin.
inline int classify(const ExternalRig& rig,const ExternalPart& part){
    if(part.vertices.empty()||part.triangles.empty()||part.skin.size()!=part.vertices.size())return 0;
    auto name=lower(part.meshName);
    auto u=part.texture.stem().u8string();
    auto tex=lower(std::string(u.begin(),u.end()));
    auto semantic=[](std::string token)->int{
        if(auto pos=token.rfind(':');pos!=std::string::npos)token.erase(0,pos+1);
        if(token.starts_with("m_"))token.erase(0,2);
        if(auto dot=token.find_last_of("._");dot!=std::string::npos&&dot+1<token.size()&&
            token.find_first_not_of("0123456789",dot+1)==std::string::npos)token.resize(dot);
        if(token=="headwear"||token=="hairclip"||token=="hairpin"||token=="hair_accessory"||
           token=="hat"||token=="tiara"||token=="headband"||token=="发饰"||token=="髪飾り")return Headwear;
        if(token=="glasses"||token=="spectacles"||token=="eyeglasses"||token=="眼鏡"||token=="眼镜")return Glasses;
        if(token=="earring"||token=="earrings"||token=="earring_l"||token=="earring_r"||
           token=="耳饰"||token=="イヤリング")return Earrings;
        if(token=="face_ship"||token=="face_accessory"||token=="facewear"||token=="面饰")return Facewear;
        return 0;
    };
    int slot=semantic(name),material=semantic(lower(part.authoredName));
    if(slot&&material&&slot!=material)return 0;
    if(!slot)slot=material;
    const bool encoded=rig.profile=="SCSP"&&tex.starts_with("acce_")&&tex.size()>6;
    if(encoded){
        int code=tex[5]=='0'?Headwear:tex[5]=='1'?Glasses:tex[5]=='2'?Earrings:
            tex[5]=='9'?Facewear:tex[5]=='4'&&name=="ribbon"?Headwear:0;
        if(!code||(slot&&slot!=code))return 0;
        if(!slot&&name!="ribbon"&&!name.starts_with("opacity"))return 0;
        slot=code;
    }
    if(!slot)return 0;
    std::set<int> checked;
    for(auto& v:part.skin){
        bool valid=false;
        for(int i=0;i<4;++i)if(v.weight[i]>0){
            if(size_t(v.index[i])>=rig.bones.size())return 0;
            valid=true;
            if(!checked.insert(v.index[i]).second)continue;
            const auto& b=rig.bones[v.index[i]];
            const auto parent=size_t(v.index[i])<rig.parents.size()?lower(rig.parents[v.index[i]]):std::string{};
            if((parent=="head"||parent=="atama")&&semantic(lower(b))==slot)continue;
            if(b!="Head"&&b!="ATAMA"&&b!="head"&&
               !(encoded&&(b=="acce"||b.starts_with("acce_"))))return 0;
        }
        if(!valid)return 0;
    }
    return slot;
}
inline int available(const ExternalRig& rig){
    int mask=0;
    for(auto& p:rig.parts)mask|=classify(rig,p);
    return mask;
}
// An SCSP M_face renderer supplies an alternative atlas, not a second head.
// Whole imports keep the original face mesh and its morphs. For an attachment
// only the transparent makeup layer may follow the carrier's head.
inline void prepareFace(ExternalRig& rig,const std::filesystem::path& source,bool whole){
    namespace fs=std::filesystem;
    if(rig.profile!="SCSP")return;
    auto folder=source;folder.replace_extension(L".facewear");
    if(!fs::is_regular_file(folder/L"manifest.json"))return;
    for(const auto& face:rig.parts){
        if(lower(face.meshName)!="face"||!face.texture.stem().wstring().ends_with(L"_face_00_col"))continue;
        const auto base=face.texture,full=folder/base.filename();
        if(!fs::is_regular_file(full)||fs::file_size(full)>32*1024*1024)return;
        if(whole){
            for(auto& part:rig.parts)if(part.texture==base)part.texture=full;
            return;
        }
        const auto layer=folder/L"acce_9_face_cutout.png";
        if(!fs::is_regular_file(layer)||fs::file_size(layer)>32*1024*1024||
            face.vertices.empty()||face.vertices.size()!=face.normals.size()||
            face.uv.size()!=face.vertices.size()||face.skin.size()!=face.vertices.size())return;
        ExternalPart patch;
        patch.meshName="face_ship";patch.texture=layer;
        // Keep the donor's UV and head binding. Lift slightly in source
        // units, independently of the importer's coordinate conversion.
        auto [lo,hi]=std::minmax_element(face.vertices.begin(),face.vertices.end(),
            [](auto a,auto b){return a[1]<b[1];});
        float lift=((*hi)[1]-(*lo)[1])*.004f;
        for(size_t j=0;j+2<face.triangles.size();j+=3){
            bool outside=true;
            for(int k=0;k<3;k++)if(face.uv.at(face.triangles[j+k])[1]<=.5f)outside=false;
            if(outside)continue;
            for(int k=0;k<3;k++){
                auto i=face.triangles[j+k];
                auto v=face.vertices[i];
                for(int c=0;c<3;c++)v[c]+=lift*face.normals[i][c];
                patch.triangles.push_back(int(patch.vertices.size()));
                patch.vertices.push_back(v);patch.normals.push_back(face.normals[i]);
                patch.uv.push_back(face.uv[i]);patch.skin.push_back(face.skin[i]);
            }
        }
        if(classify(rig,patch)==Facewear)rig.parts.push_back(std::move(patch));
        return;
    }
}
// Fit the entire donor first for its proportions. Keep only verified sections,
// with a single native head transform, no donor face or cloth simulation.
inline void retain(ExternalRig& rig,RigPlan& plan,int mask,const std::vector<int>& slots){
    auto head=std::find(plan.targets.begin(),plan.targets.end(),"Head");
    if(!mask||head==plan.targets.end()||slots.size()!=rig.parts.size())throw std::runtime_error("Invalid head attachment");
    std::vector<ExternalPart> selected;
    int actual=0;
    plan.vertices=plan.morphs=0;
    for(size_t i=0;i<slots.size();++i)if(mask&slots[i]){
        auto& p=rig.parts[i];
        actual|=slots[i];
        for(auto& w:p.skin){w={};w.index[0]=int(head-plan.targets.begin());w.weight[0]=1;}
        p.morphs.clear();
        plan.vertices+=p.vertices.size();
        selected.push_back(std::move(p));
    }
    if(actual!=mask)throw std::runtime_error("Missing separable accessories");
    rig.parts=std::move(selected);
    plan.panels.clear();plan.secondary.clear();plan.nativeSkirt.clear();
    plan.weightedTargets={{"Head",plan.vertices}};
}
}
}
