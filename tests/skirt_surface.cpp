// Offline only. Emit the existing fitted panel surface and actor anchors to stdout.
#include "NativeSkirtSkin.hpp"
#include <iostream>
#include <cctype>
#include "ExternalStreamer.hpp"
using namespace GakuActors;
using Json=nlohmann::json;

int wmain(int argc,wchar_t** argv){
    if(argc!=3)return 2;
    try{
        auto meta=Json::parse(std::ifstream(std::filesystem::path(argv[1])));
        TargetRig target;
        size_t i=0;
        for(auto& name:meta.at("names"))
            target[name.get<std::string>()].bind=meta.at("bind").at(i++).get<RigMatrix>();
        auto rig=ReadExternalRig(argv[2]);
        std::vector<std::vector<bool>> selected;
        for(auto& p:rig.parts){
            auto& mask=selected.emplace_back();
            for(auto& w:p.skin){
                float amount=0;
                for(int k=0;k<4;k++)if(w.weight[k]>0){
                    auto name=rig.bones.at(w.index[k]);
                    for(char& c:name)c=char(std::tolower((unsigned char)c));
                    if(ExternalPanelName(name,rig.profile!="PMX"))amount+=w.weight[k];
                }
                mask.push_back(amount>=.5f||p.meshName=="skirt");
            }
        }
        auto plan=FitExternalRig(rig,target);
        Json data={{"points",plan.panels}};
        std::map<RigPoint,int> ids;
        for(auto& p:plan.panels)ids.emplace(p,int(ids.size()));
        std::set<std::pair<int,int>> edges;
        std::set<int> shared;
        std::vector<RigPoint> boundary;
        std::map<RigPoint,int> fixed;
        for(size_t i=0;i<rig.parts.size();++i){
            auto& p=rig.parts[i];
            auto& mask=selected.at(i);
            if(mask.size()!=p.vertices.size())throw std::runtime_error("layout changed");
            for(size_t j=0;j<mask.size();++j)
                if(!mask[j]&&ids.contains(p.vertices[j]))shared.insert(ids.at(p.vertices[j]));
            auto index=[&](int j){
                auto v=p.vertices.at(j);
                if(mask.at(j))return ids.at(v);
                auto [it,added]=fixed.emplace(v,int(ids.size()+fixed.size()));
                if(added)boundary.push_back(v);
                return it->second;
            };
            for(size_t j=0;j<p.triangles.size();j+=3)for(int k=0;k<3;++k){
                int a=p.triangles.at(j+k),b=p.triangles.at(j+(k+1)%3);
                if(!mask.at(a)&&!mask.at(b))continue;
                int u=index(a),v=index(b);
                if(u!=v)edges.emplace(std::min(u,v),std::max(u,v));
            }
        }
        data["fixed"]=boundary;
        data["edges"]=edges;
        data["shared"]=shared;
        for(auto name:{"Hips","LeftUpLeg","RightUpLeg"})
            data[name]=target.at(name).bind;
        std::cout<<data.dump()<<'\n';
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 3;}
}
