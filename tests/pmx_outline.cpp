#include "../src/ExternalPmx.hpp"
#include <limits>

using namespace GakuActors;
using namespace GakuActors::pmx_model;

static void check(bool ok){
    if(!ok)throw std::runtime_error("PMX outline stream mismatch");
}

// Two disconnected triangles share a body atlas. The neck comes first
// in the file but becomes the last part. Other materials reuse vertex IDs.
static void fixture(const fs::path& path,float version,float width){
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    auto put=[&](auto v){out.write(reinterpret_cast<const char*>(&v),sizeof(v));};
    auto byte=[&](int v){put(static_cast<uint8_t>(v));};
    auto text=[&](std::string_view s){put(int(s.size()));out.write(s.data(),s.size());};
    out.write("PMX ",4);put(version);byte(8);
    for(int b:{1,0,1,1,1,1,1,1})byte(b);
    for(int i=0;i<4;++i)text("");
    put(6);
    for(int i=0;i<6;++i){
        put(RigPoint{float(i%3==1),float(i%3==2),float(i/3)});
        put(RigPoint{0,0,1});put(0.f);put(0.f);
        byte(0);byte(i<3?2:0);put(.25f*i);
    }
    put(15);
    for(int i:{3,4,5, 2,0,1,5,4,3, 2,1,0, 4,5,3})byte(i);
    put(1);text("T_actor_body_01_D.png");
    put(4);
    auto material=[&](const char* name,float alpha,int flags,float size,int count,int texture=-1){
        text(name);text("");put(std::array<float,4>{1,1,1,alpha});
        put(RigPoint{});put(0.f);put(RigPoint{});byte(flags);
        put(std::array<float,4>{.25f,.5f,.75f,.125f});put(size);
        byte(texture);byte(-1);byte(0);byte(1);byte(0);text("");put(count);
    };
    material("hidden",0,0x10,4,3);
    material("M_actor_body_01",1,0x11,width,6,0);
    material("other",1,0x0f,2,3);
    material("other",1,0x10,std::numeric_limits<float>::quiet_NaN(),3);
    put(3);
    int parent=-1;
    for(auto name:{"Hips","Spine","Neck"}){
        text(name);text("");put(RigPoint{});byte(parent++);put(0);put(uint16_t{});put(RigPoint{});
    }
    for(int i=0;i<(version>2.f?5:4);++i)put(0);
    out.close();
}

int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 2;
    const fs::path root=argv[1];
    if(!fs::create_directory(root))throw std::runtime_error("Expected a new test directory");
    const auto body=root/"model.pmx",wings=root/"model.wings.pmxpart",stand=root/"model.stand.pmxpart";
    const auto texture=root/"T_actor_body_01_D.png";
    std::ofstream(texture,std::ios::binary).put('T'); // Only the texture path is resolved.
    fixture(body,2.f,.75f);
    OutlineData edges;
    SourceTables source;
    auto rig=pmx_model::read(body,nullptr,&source,nullptr,&edges);
    check(edges.size()==4&&edges.size()==rig.parts.size());
    check(source.partMaterial==std::vector<size_t>{1,2,3,1});
    check(rig.parts[3].pmxSurface==Surface::Skin);
    for(int m:{0,3}){
        check(edges[m].valid&&edges[m].enabled&&edges[m].width==.75f);
        check(edges[m].color==std::array<float,4>{.25f,.5f,.75f,.125f});
    }
    check(edges[1].valid&&!edges[1].enabled&&edges[1].width==2);
    check(!edges[2].valid&&edges[2].width==0&&edges[2].color==std::array<float,4>{});
    for(size_t m=0;m<edges.size();++m){
        check(edges[m].scale.size()==rig.parts[m].vertices.size());
        for(size_t i=0;i<edges[m].scale.size();++i)
            check(edges[m].scale[i]==.25f*source.sourceIndices[m][i]);
    }
    fixture(wings,2.1f,1.25f);
    fixture(stand,2.1f,1.5f);
    rig=pmx_model::read(body,nullptr,nullptr,nullptr,&edges);
    check(edges.size()==10&&edges.size()==rig.parts.size());
    check(rig.parts[4].attachment==ExternalPart::Attachment::Wings&&edges[4].width==1.25f);
    check(rig.parts[7].attachment==ExternalPart::Attachment::Stand&&edges[7].width==1.5f);
    check(edges[4].scale==std::vector<float>{.5f,0,.25f,1.25f,1,.75f});
    auto plain=pmx_model::read(body);
    check(plain.parts.size()==rig.parts.size());
    for(size_t i=0;i<rig.parts.size();++i){
        check(edges[i].scale.size()==rig.parts[i].vertices.size());
        check(plain.parts[i].vertices==rig.parts[i].vertices&&plain.parts[i].triangles==rig.parts[i].triangles);
    }
    for(auto& file:{texture,body,wings,stand,root})check(fs::remove(file));
    return 0;
}
