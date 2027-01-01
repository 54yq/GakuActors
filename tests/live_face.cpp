#include "ExternalLiveFace.hpp"
#include "ExternalScspTeeth.hpp"
#include <cassert>

using namespace GakuActors;

static ExternalPart vowelMesh(const char* name,float gap){
    ExternalPart part;
    part.meshName=name;
    part.vertices={{0,1,.08f},{0,1,.08f}};
    for(auto key:{"a","i","u","e","o","mouth_003"})
        part.morphs.push_back({key,{{0,-gap,0},{0,0,0}}});
    part.morphs.push_back({"smile",{{.001f,0,0},{0,0,0}}});
    return part;
}

static float opening(const ExternalPart& p,const char* name){
    for(auto& m:p.morphs)if(m.name==name)return -1000*m.delta.at(0)[1];
    throw std::runtime_error("Missing lip channel");
}

static void mltdClosure(){
    ExternalPart p;
    p.meshName="face";
    p.vertices={{-.04f,1.4f,.05f},{.04f,1.4f,.05f}};
    p.morphs={{"E_metoji_l",{{.001f,-.02f,0},{}}},
              {"E_metoji_r",{{},{0,-.01f,-.002f}}},
              {"eye_003",{{.00077f,-.0154f,0},{0,-.0077f,-.00154f}}},
              {"eye_013",{{.0007f,-.014f,0},{0,-.007f,-.0014f}}},
              {"E_wink_l",{{.001f,-.008f,0},{}}}};
    auto run=[](ExternalPart input,std::string profile,bool expected){
        ExternalRig rig;rig.profile=profile;rig.parts.push_back(input);
        assert(RefineLiveFace(rig)==size_t(expected));
        auto& face=rig.parts.front();
        if(expected)input.morphs[2].delta={input.morphs[0].delta[0],input.morphs[1].delta[1]};
        assert(face.morphs.size()==input.morphs.size());
        for(size_t i=0;i<face.morphs.size();++i){
            assert(face.morphs[i].name==input.morphs[i].name);
            assert(face.morphs[i].delta==input.morphs[i].delta);
        }
        assert(!RefineLiveFace(rig));
    };
    run(p,"MLTD",true);
    for(auto profile:{"SCSP","CGSS","UMA","PMX"})run(p,profile,false);
    auto edited=p;
    edited.morphs[2].delta[1][2]+=.0001f;run(edited,"MLTD",false);
    edited=p;edited.morphs[3].delta[1][0]=.0001f;run(edited,"MLTD",false);
    edited=p;edited.meshName="eyes";run(edited,"MLTD",false);
    edited=p;edited.morphs[1].name="other";run(edited,"MLTD",false);
    edited=p;edited.morphs[1].delta.pop_back();run(edited,"MLTD",false);
    edited=p;edited.morphs.push_back(p.morphs[2]);run(edited,"MLTD",false);
}

static void scspJawInk(){
    auto face=vowelMesh("face",.017f);
    auto ink=vowelMesh("faceline",.00008f);
    ink.vertices[0][0]=.03f;
    ink.morphs.erase(ink.morphs.begin()+2); // no U on this renderer
    ink.morphs[0].delta[0][2]=.0011f;
    ink.morphs[1].delta[0][2]=.0005f;
    ink.morphs[2].delta[0][2]=.0009f;
    ink.morphs[3].delta[0][2]=.0013f;
    ink.morphs[4].delta=ink.morphs[0].delta;
    for(int i:{6,14,26,28})
        ink.morphs.push_back({NumberedRole("mouth",i),ink.morphs[i<26?1:0].delta});
    auto check=[](const char* profile,ExternalPart head,ExternalPart detail,bool sparse,bool full=false){
        ExternalRig r;
        r.profile=profile;r.parts={detail,head};
        RefineLiveFace(r);
        auto& shapes=r.parts[0].morphs;
        if(!sparse&&!full){
            assert(shapes.size()==detail.morphs.size());
            for(size_t i=0;i<shapes.size();++i)
                assert(shapes[i].name==detail.morphs[i].name&&shapes[i].delta==detail.morphs[i].delta);
            return;
        }
        assert(shapes.size()==34&&shapes.front().name=="smile");
        if(full){
            assert(std::abs(opening(r.parts[0],"mouth_007")-1.f)<.0001f);
            return;
        }
        for(int n=1;n<=33;++n){
            auto& spec=native_lips::lips[n];
            auto& s=shapes[n];
            assert(s.name==NumberedRole("mouth",n));
            if(!spec.gap||spec.basis[0]=='u'){
                assert(s.delta==std::vector<RigPoint>(detail.vertices.size()));
            }else{
                assert(s.delta==detail.morphs.at(std::string("aieo").find(spec.basis)).delta);
            }
        }
    };
    check("SCSP",face,ink,true);
    for(auto profile:{"CGSS","UMA","MLTD"})check(profile,face,ink,false);
    check("SCSP",vowelMesh("face",0),ink,false);
    check("SCSP",vowelMesh("tongue",.017f),ink,false);
    auto edited=ink;edited.meshName="face";check("SCSP",face,edited,false);
    edited=ink;edited.morphs.back().delta[0][1]=.001f;check("SCSP",face,edited,false);
    edited=ink;edited.morphs.pop_back();check("SCSP",face,edited,false);
    edited=ink;edited.morphs.push_back(ink.morphs.back());check("SCSP",face,edited,false);
    edited=ink;edited.morphs.push_back({"mouth_024",ink.morphs[0].delta});check("SCSP",face,edited,false);
    edited=ink;edited.morphs[3].delta.pop_back();check("SCSP",face,edited,false);
    edited=ink;edited.morphs.push_back({"u",{{0,-.001f,0},{}}});check("SCSP",face,edited,false,true);
}

static void scspTeeth(){
    using namespace ScspTeeth;
    ExternalRig rig;
    rig.profile="SCSP";
    auto jaw=vowelMesh("teeth",0);
    jaw.vertices={{0,.98f,.044f},{0,1.02f,.044f},{0,.98f,.044f},{0,1.02f,.044f}};
    for(auto& m:jaw.morphs)m.delta.resize(4);
    jaw.morphs[1].delta={{.018f,.019f,.027f},{.018f,-.019f,.027f},
                         {-.018f,.019f,.027f},{-.018f,-.019f,.017f}};
    rig.parts={vowelMesh("face",.018f),jaw};
    bool source=false;
    RefineLiveFace(rig,&source);
    LipTransition lip;
    LipTransition::Markers anchors;
    assert(source&&lip.fit(rig,false,&anchors));
    auto& teeth=rig.parts.back();
    Fit fit;
    assert(fit.prepare(rig,anchors)&&fit.part==&teeth);
    const auto mix=weights({{"mouth_015",40.f},{"mouth_024",50.f},{"eye_003",80.f}});
    assert((mix==Weights{10,50,0,0,0,0}));
    auto p=teeth.vertices;
    for(size_t j=0;j<p.size();++j){
        for(int c=0;c<3;++c){
            p[j][c]+=.4f*Fit::channel(teeth,15)->at(j)[c];
            for(int k=0;k<Count;++k)p[j][c]+=.01f*mix[k]*fit.offsets[k][j][c];
        }
    }
    assert(p[1][1]>1&&p[1][1]<1.002f&&std::abs(p[0][1]-.99012f)<.00001f);
    assert(std::abs((p[3][1]-p[1][1])-.0036f)<.00001f);
    assert(p[1][2]>.069f&&p[1][0]>.014f);
    assert(weights({})==Weights{}&&weights({{"mouth_024",90.f}})==Weights{});
    assert(weights({{"mouth_025",100.f}})==Weights{});
    assert(weights({{"mouth_015",60.f},{"mouth_025",40.f}})==Weights{});
    auto rise=weights({{"mouth_015",11.f}});
    assert(std::abs(rise[Retract]-100)<.001f);
    auto overlap=weights({{"mouth_015",50.f},{"mouth_024",80.f},{"mouth_023",20.f}});
    assert(overlap[A]==40&&overlap[O]==10);
    for(auto profile:{"MLTD","CGSS","UMA","SEKAI","PMX"}){
        rig.profile=profile;
        assert(!fit.prepare(rig,anchors)&&!fit.part);
    }
    rig.profile="SCSP";
    teeth.vertices[1][0]=.016f;
    assert(!fit.prepare(rig,anchors));
    teeth.vertices[1][0]=0;
    for(auto& m:teeth.morphs)if(m.name=="mouth_024")m.delta[0][0]=.001f;
    assert(!fit.prepare(rig,anchors));
}

int main(){
    scspTeeth();
    scspJawInk();
    mltdClosure();
    for(auto profile:{"SCSP","MLTD","CGSS","UMA"}){
        for(float gap:{.014f,.027f}){
            ExternalRig rig;
            rig.profile=profile;
            rig.parts={vowelMesh("tongue",.008f),vowelMesh("face",gap)};
            bool source=false;
            assert(RefineLiveFace(rig,&source)==66);
            assert(source==(rig.profile=="SCSP"));
            auto& face=rig.parts.back();
            bool sc=rig.profile=="SCSP";
            assert(std::abs(opening(face,"mouth_003")-(sc?gap*1000:std::min(23.5f,gap*1000)))<.001f);
            assert(std::abs(opening(face,"mouth_024")-(sc?gap*1000:std::min(17.f,gap*1000)))<.001f);
            assert(std::abs(opening(rig.parts.front(),"mouth_024")-
                8.f*(sc?1.f:std::min(1.f,.017f/gap)))<.001f);
            assert(opening(face,"mouth_006")==0);
            assert(face.morphs.front().name=="smile"&&face.morphs.front().delta[0][0]==.001f);
        }
    }
    ExternalRig partial;
    partial.profile="UMA";
    auto& part=partial.parts.emplace_back(vowelMesh("m_face",.015f));
    part.morphs[0].name="sourcepose_a";
    part.morphs.erase(part.morphs.begin()+1);
    assert(RefineLiveFace(partial)==0);
    assert(part.morphs.front().name=="sourcepose_a");
}
