#pragma once
#include "Catalog.hpp"
#include <filesystem>
#include <fstream>

namespace GakuActors {
inline bool MatchesExternal(const Json& rows,int instance,const std::string& id){
    return std::any_of(rows.begin(),rows.end(),[&](const auto& row){
        return !row.contains("wearMask")&&row.value("instance",0)==instance&&row.value("externalId","")==id;
    });
}

// Resolve before BuildAsync. Only the actual carrier can supply its Swing
// transforms. Never substitute another costume's weights on an existing rig.
inline Preset ExternalCarrier(const Preset& requested,const std::string& id,
                             const std::filesystem::path& bundle,const std::vector<Preset>& saved){
    if(id.empty()||bundle.empty()||!requested.factory.empty())return requested;
    try{
        const auto root=bundle.parent_path().parent_path()/"NativeSkirt";
        std::ifstream policy(root/"carrier.json");
        if(!policy)return requested;
        const auto config=Json::parse(policy);
        const auto& models=config.at("models");
        if(!models.contains(id)&&!id.starts_with("scsp_look_"))return requested;
        if(id.find_first_of("/\\:")!=std::string::npos)return requested;
        auto path=bundle.parent_path()/(id+".json");
        if(std::filesystem::file_size(path)>65536)return requested;
        auto card=Json::parse(std::ifstream(path));
        if(!card.value("nativeSkirt",true))return requested;
        if(models.contains(id)){
            if(card.at("source")!=models.at(id))return requested;
        }else{
            // The wardrobe generates a new card for hair and accessories.
            // Inherit only the verified dress, never a face or hair job.
            const auto key=card.at("jobKey").get<std::string>();
            if(!key.starts_with("scsp_m_dress_")||key.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=std::string::npos||
               !models.contains(key)||card.at("game")!="SCSP"||
               card.at("outfit").at("dress")!="root/assetbundles/"+key.substr(5)+".prefab")return requested;
            auto original=bundle.parent_path()/(key+".json");
            if(std::filesystem::file_size(original)>65536)return requested;
            const auto base=Json::parse(std::ifstream(original));
            if(base.at("game")!="SCSP"||!base.value("nativeSkirt",true)||
               base.at("source")!=models.at(key))return requested;
            const auto source=std::filesystem::u8path(card.at("source").get<std::string>());
            auto dir=source.parent_path();
            if(source.filename()!="SCSP.fbx"||!dir.filename().string().starts_with(id+"_")||
               dir.parent_path().lexically_normal()!=(root.parent_path()/"ExternalModels").lexically_normal()||
               !std::filesystem::is_regular_file(source))return requested;
            // The converter also produces looks for trousers and accessories.
            // Do not replace their carrier just because a base card was listed.
            auto report=dir/"dynamics.json";
            if(std::filesystem::file_size(report)>65536)return requested;
            const auto jobs=Json::parse(std::ifstream(report));
            if(!jobs.is_array()||jobs.size()!=1||jobs.at(0).at("profile")!="SCSP")return requested;
            const auto& drivers=jobs.at(0).at("weightedDrivers");
            if(!drivers.is_array()||std::none_of(drivers.begin(),drivers.end(),[](const Json& v){
                if(!v.is_string())return false;
                auto& n=v.get_ref<const std::string&>();
                return n.ends_with("_S")&&n.find("Skirt")!=std::string::npos;
            }))return requested;
        }
        const auto chosen=std::find_if(saved.begin(),saved.end(),[&](const Preset& p){
            return p.id==config.at("preset").get<std::string>()&&p.body==config.at("body").get<std::string>()&&!p.body.empty()&&
                   p.bodyAsset.empty()&&p.factory.empty();
        });
        if(chosen==saved.end()||chosen->id==requested.id)return requested;
        const auto key=requested.bodyAsset.empty()?"mdl_chr_"+requested.body+"_body":requested.bodyAsset;
        const auto alternative="mdl_chr_"+chosen->body+"_body";
        bool empty=false,available=false;
        std::ifstream index(root/"index.jsonl");
        for(std::string line;std::getline(index,line);){
            if(line.find(key)==std::string::npos&&line.find(alternative)==std::string::npos)continue;
            auto row=Json::parse(line);
            if(row.at("key")==key){
                if(!row.at("skins").is_array()||!row.at("skins").empty())return requested;
                empty=true;
            }
            if(row.at("key")==alternative)for(const auto& sample:row.at("skins")){
                auto file=std::filesystem::u8path(sample.at(0).get<std::string>());
                if(!file.has_root_path()&&file.parent_path().parent_path().empty()&&file.parent_path()!=".."&&
                   file.extension()==".skin"&&std::filesystem::is_regular_file(root/file))available=true;
            }
        }
        if(empty&&available)return *chosen;
    }catch(const std::exception&){/* Optional local policy. Preserve the requested preset. */}
    return requested;
}
}
