#include "ExternalPmx.hpp"
#include "ExternalLiveSurface.hpp"
#include <cassert>
#include <iostream>

using namespace GakuActors;
using namespace GakuActors::pmx_model;

// Keep the lip patch separate from the tongue even on a shared atlas.
static void testStaticFace(){
    ExternalPart part;part.pmxSurface=Surface::Face;
    std::vector<int> ids;
    auto add=[&](RigPoint a,RigPoint b,RigPoint c,int count){
        int first=int(ids.size());
        for(int i=0;i<count;i++)for(auto v:{a,b,c}){
            part.vertices.push_back(v);
            part.normals.push_back({0,0,1});
            ids.push_back(first+int(ids.size()%3));
        }
    };
    add({0,1.30f,.048f},{-.07f,1.40f,.080f},{.07f,1.49f,.028f},100);
    add({-.020f,1.32f,.030f},{.020f,1.34f,.055f},{0,1.33f,.04f},25);
    StaticFace result;
    assert(!result.identify(part,ids));
    add({-.028f,1.32f,.059f},{.028f,1.35f,.064f},{0,1.33f,.06f},24);
    assert(result.identify(part,ids));
    assert(std::abs(result.anchor[1]-1.335f)<.00001f);
    assert(result.skin[0]&&!result.skin[300]&&result.skin[375]);
    part.morphs.push_back({"mouth_024",{}});
    assert(!result.identify(part,ids)&&result.skin.empty());
    part.morphs.clear();
    add({-.025f,1.32f,.06f},{.025f,1.35f,.067f},{0,1.33f,.061f},24);
    assert(!result.identify(part,ids));
    ids.pop_back();
    assert(!result.identify(part,ids));
}

static void testJoin(){
    RigPlan plan;plan.targets={"Head","Neck","Spine"};
    ExternalPart face;
    face.pmxSurface=Surface::Face;
    face.vertices={{-.011f,1.36f,.014f},{.011f,1.36f,.014f},{0,1.37f,.03f}};
    face.normals.assign(3,{0,-1,0});
    face.skin.assign(3,RigWeight{{1},{0}});
    face.triangles={0,1,2};
    face.uv={{.2f,.3f},{.8f,.3f},{.5f,.7f}};
    auto neck=face;
    neck.pmxSurface=Surface::Body;
    neck.authoredName="neck";
    neck.vertices[0][0]+=.00001f;
    neck.vertices[2][1]-=.035f;
    neck.normals.assign(3,{0,-.8f,.6f});
    neck.triangles={1,0,2};
    auto fitted=face.normals;fitted[0]=fitted[1]={0,-.96f,.28f};
    SkinLight::JawSeam joint;
    joint.match(face,neck,plan,fitted,1.38f);
    assert(joint.find(face)&&joint.find(neck));
    std::vector<RigPoint> out;
    std::vector<float> mask{.3f,.4f,.1f},empty;
    std::vector<Texel> tint(3,{81,0,7,35}),upper=tint;
    auto saved=neck;
    assert(joinJaw(face,*joint.find(face),fitted,empty,upper)==2);
    assert(joinJaw(neck,*joint.find(neck),out,mask,tint)==2);
    assert(neck.normals==saved.normals&&neck.vertices==saved.vertices&&neck.uv==saved.uv);
    assert(out[0]==fitted[0]&&out[1]==fitted[1]&&out[2]==neck.normals[2]);
    assert(mask[0]==1&&mask[1]==1&&mask[2]==.1f&&empty.empty());
    assert((upper[0]==Texel{81,0,7,3}&&tint[1]==upper[0]&&tint[2]==Texel{81,0,7,35}));
    auto field=SkinLight::field(neck,mask,64,joint.find(neck));
    assert(!field.empty()&&field[19*64+32]==1);
    // A disabled or unmatched join must not allocate a normal stream.
    out.clear();
    assert(joinJaw(neck,{},out,mask,tint)==0&&out.empty());
    neck.authoredName="necklace";
    assert(!joinJaw(neck,*joint.find(neck),out,mask,tint)&&out.empty());
    neck.authoredName="neck";
    neck.normals.assign(3,{0,1,0});
    assert(!joinJaw(neck,*joint.find(neck),out,mask,tint)&&out.empty());
    neck.normals.assign(3,{0,0,1});
    SkinLight::JawSeam::Corners vertical{{0,{0,0,1}}};
    mask[0]=.2f;
    assert(joinJaw(neck,vertical,out,mask,tint)==1&&mask[0]==.2f);
    neck.skin[0].index[0]=2;
    SkinLight::JawSeam separate;
    separate.match(face,neck,plan,fitted,1.38f);
    assert(!separate.find(neck));
}

// Optional local source check. No PMX or texture data is bundled.
static void checkModel(const std::filesystem::path& path,bool expectMatch){
    DisplayRest rest;
    auto rig=pmx_model::read(path,nullptr,nullptr,&rest);
    rig.x=rig.z=-1;
    rest.restore(rig);
    RigPlan plan;plan.targets=rig.bones;
    size_t total=0,faces=0,anchors=0;
    for(auto& face:rig.parts)if(finish(face)==Finish::Face){
        ++faces;
        auto lip=FaceLipAnchor(face);
        if(lip[2]<.035f)continue;
        ++anchors;
        for(auto& body:rig.parts){
            if(finish(body)!=Finish::Neck&&finish(body)!=Finish::Skin)continue;
            SkinLight::JawSeam seam;
            seam.match(face,body,plan,face.normals,lip[1]);
            auto rim=seam.find(body);
            if(!rim)continue;
            std::vector<RigPoint> out;
            std::vector<float> mask(body.vertices.size());
            std::vector<Texel> colors(body.vertices.size(),{81,0,7,0});
            auto joined=joinJaw(body,*rim,out,mask,colors);
            float before=0,after=0;
            for(auto& [i,n]:*rim){
                before=std::max(before,1-SkinLight::dot(body.normals[i],n));
                after=std::max(after,1-SkinLight::dot(out.at(i),n));
            }
            for(size_t i=0;i<out.size();i++)if(!rim->contains(int(i)))assert(out[i]==body.normals[i]);
            std::cout<<"face="<<seam.find(face)->size()<<" body="<<rim->size()
                     <<" joined="<<joined<<" max(1-dot)="<<before<<" -> "<<after<<'\n';
            assert(joined==rim->size()&&after<1e-5f);
            total+=joined;
        }
    }
    std::cout<<"faces="<<faces<<" anchors="<<anchors<<" total="<<total<<std::endl;
    assert((total>0)==expectMatch);
}
int wmain(int argc,wchar_t** argv){
    testStaticFace();
    testJoin();
    bool expectMatch=true;
    for(int i=1;i<argc;i++){
        if(std::wstring_view(argv[i])==L"--unmatched")expectMatch=false;
        else checkModel(argv[i],expectMatch);
    }
}
