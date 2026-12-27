#include "../src/ExternalHairDraw.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
#include <iostream>
using namespace GakuActors;

static void checkDrawSections(){
    std::vector<ExternalPart> parts(3);
    std::vector<ExternalCloth::Panel> panels(3);
    HairField field;
    Outline::Cache ink;
    Scsp::Library scsp;
    auto key=[](const ExternalPart& p){return p.meshName;};
    for(size_t i=0;i<parts.size();++i){
        auto& p=parts[i];p.meshName="backhair"+std::to_string(i);
        p.texture="textures/hair.png";
        for(int j=0;j<300;++j){
            p.vertices.push_back({float(i),float(j%3),float(j/3)});
            p.triangles.push_back(j);p.normals.push_back({1,0,0});
            p.uv.push_back({.25f,.5f});p.skin.push_back({});
            field.strandUV[&p].push_back({float(i),float(j)});
        }
        panels[i].links.emplace_back(5,i+10);
        ink.libraries["textures"][key(p)]={.0018f,{0,0,0,1},true};
    }
    auto collect=[&](size_t stop=3){
        HairDraw draw;
        draw.collect(0,parts,panels,field,scsp,ink,key,[&](size_t i){return i<stop;});
        return draw;
    };
    auto joined=collect();
    assert(joined.slices.size()==3&&joined.geometry.vertices.size()==900);
    assert(joined.geometry.triangles.at(600)==600&&joined.geometry.triangles.back()==899);
    assert(joined.links.size()==3&&joined.links[2].first==605&&joined.links[2].second==12);
    assert(joined.reflection[610]==field.strandUV.at(&parts[2])[10]);
    assert(parts[0].vertices.size()==300&&panels[0].links.size()==1);
    assert(HairDraw::firstVertex({0,2,3,301,304},300)==3);
    assert(HairDraw::firstVertex({},300)==300);
    assert(collect(2).slices.size()==2&&collect(1).slices.empty());
    auto v=parts[1].vertices[9];parts[1].vertices[9]=parts[0].vertices[12];
    assert(collect().slices.empty());parts[1].vertices[9]=v;
    parts[1].texture="textures/other.png";
    assert(collect().slices.empty());parts[1].texture=parts[0].texture;
    parts[1].morphs.emplace_back();assert(collect().slices.empty());parts[1].morphs.clear();
    panels[1].links.clear();assert(collect().slices.empty());panels[1].links.emplace_back(5,11);
    Scsp::Plane plane;
    scsp.bindings[key(parts[1])][Scsp::Line]=&plane;
    assert(collect().slices.empty());scsp.bindings.clear();
    auto& width=ink.libraries.at("textures").at(key(parts[1])).width;
    width=0;assert(collect().slices.empty());width=.0018f;
    field.strandUV.at(&parts[1]).pop_back();assert(collect().slices.empty());
}

// Optional arguments: native target.json followed by converted SCSP FBXs.
int wmain(int argc,wchar_t** argv){
    checkDrawSections();
    assert(HairField::scspSlot("HairDetail_FrontHairB")=="backhair");
    assert(HairField::scspSlot("hairdetail_thinhair")=="backhair");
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
