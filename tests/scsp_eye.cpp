#include "ExternalScspEye.hpp"
#include "ExternalEyeVisibility.hpp"
#include <cassert>
#include <iostream>
#include <nlohmann/json.hpp>

using namespace GakuActors;

static Scsp::ScleraField reference(){
    std::vector<RigPoint> pts,ns;
    std::set<int> ids;
    for(int side:{-1,1})for(int i=0;i<4;++i)for(int j=0;j<3;++j){
        ids.insert(int(pts.size()));
        pts.push_back({side*(.02f+i*.012f),1.36f+j*.014f,.06f});
        float x=side*(.2f+i*.09f),y=-.1f+j*.02f;
        ns.push_back({x,y,std::sqrt(1-x*x-y*y)});
    }
    Scsp::ScleraField ref;
    assert(!ref.prepare(pts,ns,{0,1}));
    assert(ref.prepare(pts,ns,ids));
    auto invalid=ns;
    invalid[0][2]=-1;
    assert(!ref.prepare(pts,invalid,ids)&&ref.eyes[0].empty()&&ref.eyes[1].empty());
    assert(ref.prepare(pts,ns,ids));
    return ref;
}

static void check(const ExternalPart& part,const Scsp::ScleraField& ref){
    auto sheet=EyeVisibility::orient(part.vertices,part.triangles);
    assert(sheet.valid);
    const auto& tri=sheet.indices.empty()?part.triangles:sheet.indices;
    std::vector<RigPoint> out;
    assert(ref.fit(part,out)==part.vertices.size());
    for(size_t i=0;i<tri.size();i+=3){
        auto a=part.vertices.at(tri[i]),b=part.vertices.at(tri[i+1]),c=part.vertices.at(tri[i+2]);
        assert((b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1])>=-1e-10f);
    }
    for(size_t i=0;i<out.size();++i){
        auto n=out[i];
        assert(n[2]>.75f&&n[0]*part.vertices[i][0]>0&&part.normals[i][2]<0);
        assert(std::abs(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]-1)<1e-5f);
    }
}

int wmain(int argc,wchar_t** argv){
    auto ref=reference();
    ExternalPart part;
    part.vertices={{-.05f,1.4f,.05f},{-.02f,1.38f,.05f},{-.03f,1.36f,.06f}};
    part.triangles={0,1,2};
    part.normals.assign(3,{0,0,-1});
    check(part,ref);
    std::vector<RigPoint> out;
    assert(!Scsp::ScleraField{}.fit(part,out)&&out.empty());
    part.normals[0][2]=1;
    assert(!ref.fit(part,out)&&out.empty());
    part.normals[0][2]=-1;
    part.vertices[0][0]=.05f;
    assert(!ref.fit(part,out)&&out.empty());
    if(argc==1)return 0;
    assert(argc>=3);
    nlohmann::json j;std::ifstream(std::filesystem::path(argv[1]))>>j;
    TargetRig target;
    for(auto& [k,v]:j.items())target[k].bind=v.get<RigMatrix>();
    for(int i=2;i<argc;++i){
        auto rig=ReadExternalRig(argv[i]);
        assert(rig.profile=="SCSP");
        FitExternalRig(rig,target);
        int eyes=0;
        for(auto& p:rig.parts)if(p.meshName.starts_with("eyesclera_")){
            check(p,ref);
            std::cout<<p.meshName<<" "<<p.vertices.size()<<" ";
            ++eyes;
        }
        assert(eyes==2);
        std::cout<<"OK\n";
    }
}
