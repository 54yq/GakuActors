#include "../src/ExternalHair.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
#include <iostream>
using namespace GakuActors;

// Optional arguments: native target.json followed by converted SCSP FBXs.
int wmain(int argc,wchar_t** argv){
    assert(HairField::scspSlot("FrontHair")=="fronthair");
    assert(HairField::scspSlot("frontHair02")=="fronthair");
    assert(HairField::scspSlot("sideHair_01")=="sidehair");
    assert(HairField::scspSlot("BACKHAIR-2")=="backhair");
    assert(HairField::scspSlot("backlongHair")=="backhair");
    assert(HairField::scspSlot("backLongHair03")=="backhair");
    for(auto name:{"HairPin01","frontHairAccessory","frontHair01_extra","InBack","hair"})
        assert(HairField::scspSlot(name).empty());
    if(argc==1)return 0;
    TargetRig target;
    auto doc=nlohmann::json::parse(std::ifstream(std::filesystem::path(argv[1])));
    for(auto& [name,m]:doc.items())target[name].bind=m.get<RigMatrix>();
    for(int i=2;i<argc;++i){
        auto rig=ReadExternalRig(argv[i]);
        assert(rig.profile=="SCSP");
        FitExternalRig(rig,target);
        auto path=std::filesystem::path(argv[i]);
        HairField field;
        field.load(path.replace_extension(".live"),rig.profile);
        auto front=std::find_if(rig.parts.begin(),rig.parts.end(),[](auto& p){
            return HairField::scspSlot(p.meshName)=="fronthair";
        });
        assert(front!=rig.parts.end());
        field.prepare(rig,*front,1,1,true);
        size_t total=0;
        for(auto& p:rig.parts)if(!HairField::scspSlot(p.meshName).empty()){
            assert(field.strandUV.at(&p).size()==p.vertices.size());
            total+=p.vertices.size();
        }
        assert(total>0&&field.matched==total&&!field.missing);
        std::cout<<path.parent_path().filename().string()<<" sections="<<field.strandUV.size()
                 <<" corners="<<total<<" rms="<<field.fitError<<"\n";
    }
}
