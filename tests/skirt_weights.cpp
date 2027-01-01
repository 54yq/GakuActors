// Offline comparison of imported FBX corner weights before and after FitExternalRig.
// Arguments: bind dictionary (or recorded rig.json), FBX, optional NativeSkirt index root.
// Only the body dictionary may select a native skin. Never fabricate animation tracks.
#include "NativeSkirtSkin.hpp"
#include "ExternalStreamer.hpp"
#include <iostream>
#include <cctype>
using namespace GakuActors;
using Json=nlohmann::json;
namespace fs=std::filesystem;

int wmain(int argc,wchar_t** argv){
    if(argc!=3&&argc!=4){
        std::cerr<<"usage: skirt_weights rig.json model.fbx [NativeSkirt]\n";
        return 2;
    }
    try{
        fs::path file=argv[1];
        auto meta=Json::parse(std::ifstream(file));
        TargetRig target;
        if(meta.contains("names")){
            size_t i=0;
            for(auto& name:meta.at("names"))
                target[name.get<std::string>()].bind=meta.at("bind").at(i++).get<RigMatrix>();
        }else for(auto& [name,m]:meta.items())target[name].bind=m.get<RigMatrix>();
        NativeSkirtSkin native;
        if(argc==4){
            auto body="mdl_chr_"+file.stem().string()+"_body";
            for(auto& item:fs::directory_iterator(argv[3])){
                if(!item.is_directory())continue;
                auto key=item.path().filename().string();
                if(!key.ends_with("-"+std::to_string(target.size())))continue;
                if(native.find(argv[3],std::stoi(key),int(target.size()),target,body))break;
            }
            if(!native.source.starts_with(body+"_"))throw std::runtime_error("No matched native sample");
        }
        auto source=ReadExternalRig(argv[2]);
        auto rig=source;
        auto plan=FitExternalRig(rig,target,&native);
        // bindings may be redirected by final panel votes. The names count
        // weighted drivers, not independent physical degrees of freedom.
        std::set<std::string> original,drivers,bound;
        std::map<std::string,std::string> mapping;
        for(auto& b:plan.bindings)mapping[b.source]=b.target;
        // Only a consistency signature, never an identity or security check.
        uint64_t signature=14695981039346656037ULL;
        auto feed=[&](const void* data,size_t length){
            auto bytes=static_cast<const unsigned char*>(data);
            for(size_t i=0;i<length;++i)signature=(signature^bytes[i])*1099511628211ULL;
        };
        size_t count=0,staticCount=0,zero=0;
        double total=0,hip=0,leg=0,swing=0,removed=0,added=0,bindingMass=0;
        for(size_t i=0;i<source.parts.size();++i){
            auto& p=source.parts[i];
            auto& q=rig.parts.at(i);
            if(q.skin.size()!=p.skin.size()||p.meshName!=q.meshName)throw std::runtime_error("Corner ordering changed");
            for(size_t j=0;j<p.skin.size();++j){
                auto& w=p.skin[j];
                double mass=0,remapped=0;
                std::vector<std::string> names;
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    auto name=source.bones.at(w.index[k]),lower=name;
                    for(auto& c:lower)c=char(std::tolower((unsigned char)c));
                    if(!ExternalPanelName(lower,true))continue;
                    names.push_back(name);mass+=w.weight[k];
                    if(mapping.at(name).ends_with("_S"))remapped+=w.weight[k];
                }
                if(mass<.5&&p.meshName!="skirt")continue;
                for(auto& name:names){
                    original.insert(name);
                    if(mapping.at(name).ends_with("_S"))bound.insert(mapping.at(name));
                }
                ++count;total+=mass;bindingMass+=remapped;
                auto& a=q.skin[j];
                feed(q.vertices[j].data(),3*sizeof(float));
                double moving=0,sum=0;
                for(int k=0;k<4;++k)if(a.weight[k]>0){
                    auto& n=plan.targets.at(a.index[k]);
                    feed(n.c_str(),n.size()+1);
                    feed(&a.weight[k],sizeof(float));
                    sum+=a.weight[k];
                    if(n.ends_with("_S")&&(n.find("Skirt")!=n.npos||n.find("Jacket")!=n.npos)){
                        drivers.insert(n);moving+=a.weight[k];
                    }
                    if(n=="Hips")hip+=a.weight[k];
                    if(n.ends_with("UpLeg"))leg+=a.weight[k];
                }
                if(!(std::abs(sum-1)<.0001))throw std::runtime_error("Unnormalised weights");
                swing+=moving;removed+=std::max(0.,mass-moving);added+=std::max(0.,moving-mass);
                staticCount+=moving==0;zero+=mass==0;
            }
        }
        std::cout<<Json{{"signature",std::to_string(signature)},{"profile",rig.profile},{"native",plan.nativeSkirt},{"corners",count},
            {"sourceBones",original.size()},{"bindingTargets",bound.size()},{"finalBones",drivers.size()},
            {"sourceMass",total},{"bindingSwingMass",bindingMass},{"swing",swing},{"hips",hip},{"legs",leg},
            {"lost",removed},{"gained",added},{"noSwing",staticCount},{"noSource",zero}}.dump()<<'\n';
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 3;}
}
