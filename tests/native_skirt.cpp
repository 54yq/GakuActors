#include "../src/NativeSkirtSkin.hpp"
#include "../src/ExternalHair.hpp"
#include "../src/RearHairFit.hpp"
#include <iostream>
#include <cassert>
using namespace GakuActors;
static void roundedMaterialCorners(){
    ExternalRig rig;
    rig.bones={"a","b","a"};
    rig.parts.resize(5);
    std::vector<std::pair<size_t,size_t>> panels;
    std::vector<NativeSkirtSkin::SourceCorner> source;
    for(size_t i=0;i<rig.parts.size();++i){
        auto& part=rig.parts[i];
        part.vertices={{.1f,0,0}};
        part.skin={RigWeight{{1},{int(i)}}};
        panels.emplace_back(i,0);
        source.push_back({{.05f,0,0},RigWeight{{1},{0}}});
    }
    source[1].point[0]=std::nextafter(.05f,1.f);
    source[1].skin.index[0]=2;
    source[2].skin.index[0]=1;
    source[3].point[0]+=.001f;
    rig.parts[4].vertices[0][0]+=.001f;
    NativeSkirtSkin::keepSeams(rig,panels,source);
    assert(rig.parts[1].skin[0].index[0]==0);
    for(int i=2;i<5;++i)assert(rig.parts[i].skin[0].index[0]==i);
}
static void panelContinuity(){
    std::vector<RigWeight> weights(4);
    for(int i=0;i<4;i++){weights[i].index[0]=i;weights[i].weight[0]=1;}
    // A disconnected fold at the same position and an unconnected waist
    // vertex must not take any influence from this edge.
    NativeSkirtSkin::smoothPanels(weights,{{0,0,0},{.02f,0,0},{0,0,0},{0,.02f,0}},{{0,1}});
    for(int i=0;i<2;i++){
        assert(weights[i].index[0]==i&&weights[i].index[1]==1-i);
        assert(weights[i].weight[0]>.5f&&weights[i].weight[1]>.1f);
        assert(std::abs(weights[i].weight[0]+weights[i].weight[1]-1)<1.e-6f);
    }
    assert(weights[0].weight[0]==weights[1].weight[0]);
    for(int i=2;i<4;i++)assert(weights[i].weight[0]==1&&weights[i].index[0]==i);
}
static void fixedBoundary(){
    std::vector<RigWeight> w(3);
    for(int i=0;i<3;i++){w[i].index[0]=i;w[i].weight[0]=1;}
    NativeSkirtSkin::smoothPanels(w,{{0,0,0},{.04f,0,0},{.04f,0,0}},{{0,2}},2,.46f,1);
    assert(w[0].index[1]==2&&w[0].weight[1]>.4f&&w[0].weight[1]<.46f);
    for(int i=1;i<3;i++)assert(w[i].weight[0]==1&&w[i].index[0]==i);
}
static void thighBindingPreservesShape(){
    ExternalRig rig;rig.profile="SCSP";
    auto& part=rig.parts.emplace_back();
    part.vertices={{.12f,.73f,0},{.12f,.73f,0},{.12f,.73f,0},{0,.73f,0},{.12f,.94f,0},{.28f,.73f,0}};
    auto before=part.vertices;
    NativeSkirtSkin::clearThighs(rig,{{0,0},{0,1},{0,3},{0,4},{0,5}},
                                 {-.072f,.88f,0},{.072f,.88f,0});
    assert(part.vertices==before);
    auto control=rig;
    control.profile="CGSS";
    NativeSkirtSkin::clearThighs(control,{{0,0},{0,1},{0,3},{0,4},{0,5}},
                                 {-.072f,.88f,0},{.072f,.88f,0});
    const auto& v=control.parts[0].vertices;
    assert(v[0]==v[1]&&v[0][0]>.13f&&v[0][0]<.144f);
    for(size_t j=2;j<v.size();++j)assert(v[j]==before[j]);
    auto coupled=rig;
    NativeSkirtSkin::clearThighs(coupled,{{0,0},{0,1},{0,3},{0,4},{0,5}},
                                 {-.072f,.88f,0},{.072f,.88f,0},{},true);
    assert(coupled.parts[0].vertices==v);
    part.vertices={{.07f,.73f,.12f},{-.07f,.73f,.12f},{.07f,.73f,-.12f}};
    part.skin.resize(3);
    for(auto& w:part.skin)w.weight[0]=1;
    NativeSkirtSkin::Cuffs sewn;
    sewn.anchors[3].insert({.07f,.73f,.09f});
    sewn.lining.emplace(part.vertices[0],part.skin[0]);
    auto outer=part.vertices[0];
    part.vertices.push_back({outer[0],outer[1],outer[2]+.001f});
    part.skin.emplace_back().weight[0]=1;
    NativeSkirtSkin::clearThighs(rig,{{0,0},{0,1},{0,2},{0,3}},
        {-.072f,.88f,0},{.072f,.88f,0},sewn);
    assert(part.vertices[3][2]==outer[2]+.001f&&part.skin[3].weight[0]==1);
    assert(part.skin[0].index[1]==3&&part.skin[0].weight[1]>.2f&&part.skin[0].weight[1]<.3f);
    assert(part.skin[1].weight[0]==1&&part.skin[2].weight[0]==1);
}
static void registeredLining(){
    ExternalRig rig;
    auto& part=rig.parts.emplace_back();
    RigPlan plan;
    plan.targets={"OuterSkirt1_S","OuterSkirt2_S","Hips"};
    std::vector<std::pair<size_t,size_t>> panels;
    for(int i=0;i<5;i++){
        float x=i==0?.18f:i==2?.13f:.176f;
        for(auto point:std::array<RigPoint,3>{{{x,.7f,0},{x,.76f,0},{x,.7f,.04f}}}){
            panels.emplace_back(0,part.vertices.size());
            if(i==3)point[1]+=.002f;
            if(i==4)point[2]+=.002f;
            part.vertices.push_back(point);
            auto& w=part.skin.emplace_back();
            w.index[0]=i==0?0:i==4?2:1;w.weight[0]=1;
        }
    }
    part.triangles={0,1,2,3,5,4,6,8,7,9,10,11,12,14,13};
    auto rest=part.vertices;
    NativeSkirtSkin::matchLining(rig,panels,plan,.072f);
    assert(rest==part.vertices);
    for(int i=0;i<15;i++)assert(part.skin[i].index[0]==(i<6?0:i<12?1:2));
}
static void strandSupport(){
    ExternalRig rig;
    auto& wing=rig.parts.emplace_back();
    wing.attachment=ExternalPart::Attachment::Wings;
    wing.vertices={{.15f,1.1f,-.19f},{1.f,1.f,-.6f}};
    float reserve=RearHairFit::clearance(rig,{.11f,1.25f,0},.11f);
    assert(reserve>.1f&&reserve<.13f);
    ExternalPart hair;
    hair.vertices={{0,1.55f,-.12f},{0,1.25f,-.15f},{0,1.08f,-.19f},
                   {0,1.25f,-.15f},{.05f,1.2f,-.2f},{.04f,1.1f,.12f}};
    hair.triangles={0,1,2,3,4,5};
    for(auto& point:hair.vertices){
        auto& w=hair.skin.emplace_back();
        w.index[0]=2;w.index[1]=1;w.weight[0]=.7f;w.weight[1]=.3f;
    }
    auto rest=hair.vertices;
    RearHairFit::apply(hair,0,1,1.25f,.11f,reserve);
    assert(hair.vertices[0]==rest[0]&&hair.vertices[5]==rest[5]);
    assert(hair.vertices[1]==hair.vertices[3]&&hair.vertices[2][2]<rest[2][2]);
    for(auto& w:hair.skin){
        float sum=0;
        for(float weight:w.weight){assert(weight>=0);sum+=weight;}
        assert(std::abs(sum-1)<1.e-5f);
    }
    for(int j=0;j<4;j++)assert(hair.skin[1].weight[j]==hair.skin[3].weight[j]);
    assert(hair.skin[2].index[0]==0&&hair.skin[2].weight[0]<1);
    assert(hair.skin[5].index[0]==0&&hair.skin[5].weight[0]<1);
    ExternalPart tail;
    tail.vertices={{.33f,.94f,-.25f},{0,.94f,-.25f}};
    tail.skin.resize(2);
    for(auto& w:tail.skin){w.index[0]=2;w.weight[0]=1;}
    RearHairFit::apply(tail,0,1,1.25f,.11f,reserve,3);
    auto share=[](const RigWeight& w){
        for(int j=0;j<4;j++)if(w.index[j]==3)return w.weight[j];
        return 0.f;
    };
    assert(share(tail.skin[0])>.4f&&share(tail.skin[0])<.5f&&share(tail.skin[1])==0);
}
int wmain(int argc,wchar_t** argv){
    registeredLining();strandSupport();
    roundedMaterialCorners();panelContinuity();fixedBoundary();thighBindingPreservesShape();
    if(argc<7)return 2;
    TargetRig target;
    for(int i:{2,3}){
        auto data=nlohmann::json::parse(std::ifstream(std::filesystem::path(argv[i])));
        for(auto& [name,v]:data.items())target[name].bind=v.get<RigMatrix>();
    }
    int count=_wtoi(argv[4]),bones=_wtoi(argv[5]);
    NativeSkirtSkin skin;
    auto body="mdl_chr_"+std::filesystem::path(argv[3]).stem().string()+"_body";
    if(!skin.find(argv[1],count,bones,target,body)||!skin.source.starts_with(body+"_"))return 3;
    auto mismatch=target;
    for(auto& [key,t]:mismatch)t.bind[12]+=.01f;
    NativeSkirtSkin wrong;
    if(wrong.find(argv[1],count,bones,mismatch,body)||wrong.find(argv[1],count,bones,target,"mdl_chr_invalid_body"))return 4;
    std::cout<<skin.source<<std::endl;
    for(int n=6;n<argc;n++){
        auto rig=ReadExternalRig(argv[n]);
        auto plain=rig;
        auto fallback=FitExternalRig(plain,target);
        auto plan=FitExternalRig(rig,target,&skin);
        if(plan.panels.empty()!=plan.nativeSkirt.empty())return 5;
        auto live=std::filesystem::path(argv[n]).replace_extension(".live");
        if(rig.profile=="SCSP"&&std::filesystem::exists(live)){
            HairField gpu;
            gpu.load(live,rig.profile);
            for(const auto& hair:rig.parts)if(FaceKey(hair.meshName).find("hair")!=std::string::npos){
                gpu.prepare(rig,hair,1,1,true);
                if(gpu.missing||!gpu.matched)return 13;
                std::cout<<"reflection fit "<<gpu.fitError<<" / "<<gpu.radius*gpu.fittedScale*.1f<<std::endl;
                break;
            }
        }
        size_t moving=0,vertices=0,other=0;
        std::map<RigPoint,std::set<std::string>> cuffs;
        for(auto& p:rig.parts)for(size_t j=0;j+2<p.triangles.size();j+=3)
            for(int k=0;k<3;k++){
                auto a=p.triangles[j+k];
                if(!plan.panels.count(p.vertices[a]))continue;
                for(int l=0;l<3;l++){
                    auto b=p.triangles[j+l];
                    if(plan.panels.count(p.vertices[b]))continue;
                    auto& w=p.skin[b];
                    for(int r=0;r<4;r++)if(w.weight[r]>0)
                        cuffs[p.vertices[a]].insert(plan.targets.at(w.index[r]));
                }
            }
        std::map<RigPoint,std::map<std::string,float>> seams;
        for(size_t i=0;i<rig.parts.size();i++){
            auto& p=rig.parts[i];
            for(size_t j=0;j<p.skin.size();j++){
                auto& w=p.skin[j];
                std::map<std::string,float> weights;
                float sum=0;
                for(int z=0;z<4;z++)if(w.weight[z]>0){
                    auto key=plan.targets.at(w.index[z]);
                    weights[key]+=w.weight[z];sum+=w.weight[z];
                    if(plan.bones.at(w.index[z]).bind!=target.at(key).bind)return 6;
                }
                if(!(std::abs(sum-1)<.0001f))return 7;
                if(!plan.panels.count(p.vertices[j])){
                    if(plan.panels.empty()&&p.vertices[j]!=plain.parts[i].vertices[j])return 8;
                    for(auto& [key,wgt]:weights)if(key.find("Skirt")!=std::string::npos)++other;
                    continue;
                }
                if(auto it=seams.find(p.vertices[j]);it!=seams.end()&&it->second!=weights)return 9;
                seams[p.vertices[j]]=weights;
                bool dynamic=false;
                for(auto& [key,wgt]:weights){
                    if(key.find("Skirt")!=std::string::npos)dynamic=true;
                    else if(key.find("UpLeg")!=std::string::npos){
                        if(cuffs[p.vertices[j]].count(key)&&wgt<=.5f)continue;
                        auto v=p.vertices[j];
                        bool supported=false;
                        if(key=="LeftUpLeg"||key=="RightUpLeg")for(const auto& [point,keys]:cuffs){
                            if(!keys.count(key)||v[0]*point[0]<=0)continue;
                            float dx=v[0]-point[0],dy=v[1]-point[1],dz=v[2]-point[2];
                            if(dx*dx+dy*dy+dz*dz<.24f*.24f)supported=true;
                        }
                        if(!supported||wgt>.5f)return 12;
                    }else if(key!="Hips"&&!key.starts_with("Spine"))return 10;
                }
                moving+=dynamic;++vertices;
            }
        }
        if(!plan.panels.empty()&&!moving)return 11;
        std::cout<<n-5<<" "<<rig.profile<<" layers="<<plan.nativeLayers[0]<<"/"<<plan.nativeLayers[1]<<"/"<<plan.nativeLayers[2]
                 <<" moving="<<moving<<" corners="<<vertices<<" transitions="<<plan.nativeTransitions<<" other="<<other<<std::endl;
    }
}
