#include "ExternalCgssHead.hpp"
#include <cassert>

using namespace GakuActors;
using namespace GakuActors::CgssHead;

static ExternalPart part(bool hair){
    ExternalPart p{};
    p.meshName=hair?"ActorsHair":"M_Head";
    p.authoredName=hair?"ActorsHair_1":"face";
    p.texture="head.png";
    for(auto key:{"SourcePose_A","eye_l_smile","eye_r_smile"})p.morphs.push_back({key,{}});
    return p;
}
static void corner(ExternalPart& p,int id,bool anchor){
    p.triangles.push_back(int(p.vertices.size()));
    p.vertices.push_back({.001f*id,1.4f,-.070f});
    p.normals.push_back({0,0,1});
    p.uv.push_back({id*.01f,.7f});
    RigWeight w{};
    w.weight[0]=anchor?.8999999f:1.f;w.weight[1]=1.f-w.weight[0];w.index[1]=1;
    p.skin.push_back(w);
    for(size_t j=0;j<3;j++)
        p.morphs[j].delta.push_back({0,id>=0&&id/3==int(j)?.005f:0.f,0});
}
static void testObjectAtlas(){
    ExternalRig rig;
    rig.profile="CGSS";
    ExternalPart piece;
    piece.meshName="ActorsHair";
    piece.authoredName="ActorsHair_1";
    piece.texture="tx_chr0123_4567_obj_hq.png";
    piece.uv.push_back({1.25f,.5f});
    piece.skin.push_back({{1},{2}});
    rig.parts.push_back(piece);
    assert(!separateProps(rig));
    piece.texture="tx_chr0123_4567_hq.png";
    rig.parts.push_back(piece);
    assert(separateProps(rig)==1);
    assert(rig.parts[0].meshName=="ActorsHeadProp"&&rig.parts[1].meshName=="ActorsHair");
    assert(rig.parts[0].uv[0][0]==1.25f&&rig.parts[0].skin[0].index[0]==2);
    assert(!separateProps(rig));
}
static void testSwitchableIris(){
    ExternalRig rig;
    rig.profile="CGSS";
    rig.bones={"Eye_L","Eye_R","EX_eye_L_03","EX_eye_R_03","EX_eye_L_04","EX_eye_R_04"};
    rig.parents={"Head","Head","Eye_L","Eye_R","Eye_L","Eye_R"};
    auto& face=rig.parts.emplace_back();
    face.meshName="M_Head";
    for(int i=0;i<6;++i){
        float x=i%2?.04f:-.04f;
        float z=i<4?-.06f:.02f;
        rig.origins.push_back({x,1.5f,z});
        if(i<2)continue;
        for(auto v:{RigPoint{x,1.49f,z},RigPoint{x+.01f,1.50f,z},RigPoint{x,1.51f,z}}){
            face.triangles.push_back(int(face.vertices.size()));
            face.vertices.push_back(v);
            face.skin.push_back({{1},{i}});
        }
    }
    auto bad=rig;bad.origins[3][2]+=.08f;
    assert(!bindIrisChildren(bad)&&bad.parts[0].skin[0].index[0]==2);
    bad=rig;bad.origins[4]=bad.origins[0];assert(!bindIrisChildren(bad));
    bad=rig;bad.parents[2]="Head";assert(!bindIrisChildren(bad));
    bad=rig;bad.parts[0].skin[1].index[0]=4;assert(!bindIrisChildren(bad));
    bad=rig;bad.parts[0].skin[7].index[0]=0;assert(!bindIrisChildren(bad));
    bad=rig;bad.profile="UMA";assert(!bindIrisChildren(bad));
    assert(bindIrisChildren(rig)==6);
    assert(!bindIrisChildren(rig));
    for(int i=0;i<12;++i)assert(face.skin[i].index[0]==(i<6?i/3:2+i/3));
}
int main(){
    testSwitchableIris();
    testObjectAtlas();
    ExternalRig r{};
    r.profile="CGSS";r.bones={"Head","Hair_back"};
    r.parts.push_back(part(false));r.parts.push_back(part(true));
    for(int i=0;i<3;i++)corner(r.parts[0],20+i,false);
    Controls original;
    for(int j=1;j<=10;j++)for(int id:{0,j,j+1}){
        corner(r.parts[1],id,id==0);
        original[1].push_back(id);
    }
    // The strand shares a position, but no control point, with the skin.
    for(int i=0;i<3;i++){
        corner(r.parts[1],i==0?0:11+i,true);original[1].push_back(12+i);
    }
    auto control=r;control.profile="UMA";assert(!repair(control,original));
    control=r;control.parts[1].texture="other.png";assert(!repair(control,original));
    control=r;control.parts[1].morphs[1].delta.assign(33,{});assert(!repair(control,original));
    control=r;control.parts[1].skin[1].weight[1]=.4f;assert(!repair(control,original));
    assert(repair(r,original)==30);
    assert(r.parts[0].vertices.size()==33&&r.parts[1].vertices.size()==3);
    assert(!repair(r,original));
    for(auto& p:r.parts)for(size_t j=0;j<p.vertices.size();j++){
        assert(p.triangles[j]==int(j)&&p.uv.size()==p.vertices.size());
        for(auto& m:p.morphs)assert(m.delta.size()==p.vertices.size());
    }
    auto& face=r.parts[0];
    face.normals[0]={0,0,-1};face.morphs[1].delta[0]={.04f,0,.14f};
    face.normals[1]={0,0,-1};face.vertices[1][2]=.04f;
    face.normals[2]={0,0,-1};face.morphs[1].delta[2]={.04f,0,.02f};
    auto before=face;
    assert(lightEyeSheets(r)==1);
    assert(face.normals[0][2]>.9f&&face.normals[1][2]==-1&&face.normals[2][2]==-1);
    assert(face.triangles==before.triangles&&face.vertices==before.vertices&&face.uv==before.uv);
    assert(face.morphs[1].delta==before.morphs[1].delta);
    assert(lightEyeSheets(r)==0);
}
