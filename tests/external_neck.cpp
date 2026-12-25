#include "../src/ExternalSkinLight.hpp"
#include "../src/ExternalPmx.hpp"
#include "../src/ExternalLiveSurface.hpp"
#include "../src/PmxLighting.hpp"
#include <nlohmann/json.hpp>
#include <iostream>

using namespace GakuActors;
using Json=nlohmann::json;

// Run with target.json and the external card paths. Measure actual face
// vertices against their pre-fit locations, independently of carrier height.
int wmain(int argc,wchar_t** argv){
    if(argc<3)return 2;
    TargetRig target;
    auto data=Json::parse(std::ifstream(std::filesystem::path(argv[1])));
    for(auto& [key,m]:data.items())target[key].bind=m.get<RigMatrix>();
    RigPoint shoulder{};
    if(!SkinLight::pivot(target,"LeftArm",shoulder))return 3;
    int failed=0;
    for(int arg=2;arg<argc;++arg)try{
        auto card=Json::parse(std::ifstream(std::filesystem::path(argv[arg])));
        auto file=std::filesystem::u8path(card.at("source").get<std::string>());
        bool pmx=card.at("game")=="PMX";
        auto rig=pmx?pmx_model::read(file):ReadExternalRig(file);
        rig.fixedHair=card.value("fixedHair",false);
        auto source=rig;
        auto plan=pmx?pmx_model::fit(rig,target):FitExternalRig(rig,target);
        auto armKey=rig.profile=="MLTD"?"KATA_L":(rig.profile=="UMA"||rig.profile=="CGSS")?"Arm_L":"LeftArm";
        auto it=std::find(source.bones.begin(),source.bones.end(),armKey);
        auto arm=source.origins.at(it-source.bones.begin());
        float error=0,low=100,normalError=0,seamTravel=0;
        size_t points=0;
        for(size_t j=0;j<rig.parts.size();++j){
            auto& p=rig.parts[j];
            auto key=FaceKey(p.meshName);
            bool face=pmx?p.pmxSurface==ExternalPart::PmxSurface::Face:
                key=="face"||key=="m_head"||(key=="m_face"&&rig.profile!="SCSP");
            auto& original=source.parts.at(j);
            // The CGSS UV cut may already be open in the source. Compare
            // welded vertices to the centroid of their actual contributors.
            std::map<RigPoint,std::pair<RigPoint,int>> welded;
            if(rig.profile=="CGSS"&&key=="m_body"){
                for(size_t i=0;i<p.vertices.size();++i){
                    auto& [sum,count]=welded[p.vertices[i]];
                    for(int c=0;c<3;++c)sum[c]+=original.vertices.at(i)[c];
                    ++count;
                }
            }
            for(size_t i=0;i<p.vertices.size();++i){
                auto v=original.vertices.at(i);
                if(v[1]<arm[1]||std::abs(v[0])>std::abs(arm[0]))continue;
                if(!face){
                    if(!p.neckSurface&&!key.starts_with("bodyskin")&&key!="body"&&key!="m_body"&&
                       !(pmx&&(pmx_model::finish(p)==pmx_model::Finish::Skin||
                               pmx_model::finish(p)==pmx_model::Finish::Neck)))continue;
                }else low=std::min(low,v[1]-arm[1]);
                ++points;
                if(!welded.empty()){
                    auto& [sum,count]=welded.at(p.vertices[i]);
                    for(int c=0;c<3;++c){
                        seamTravel=std::max(seamTravel,std::abs(v[c]-sum[c]/count));
                        v[c]=sum[c]/count;
                    }
                }
                error=std::max(error,std::abs(p.vertices[i][0]-v[0]*rig.x));
                for(int c=1;c<3;++c){
                    float relative=(v[c]-arm[c])*(c==2?rig.z:1);
                    error=std::max(error,std::abs(p.vertices[i][c]-shoulder[c]-relative));
                }
                auto n=original.normals.at(i);
                n[0]*=rig.x;n[2]*=rig.z;
                for(int c=0;c<3;++c)normalError=std::max(normalError,
                    std::abs(p.normals[i][c]-(plan.invertedNormals?-n[c]:n[c])));
            }
        }
        if(card.value("liveFace",pmx))RefineLiveFace(rig);
        if(card.value("neckResponse",-1)>=0)SplitNeckSurface(rig,plan);
        float chin=ChinLevel(rig);
        size_t upright=0,biased=0,previous=0;
        for(auto& p:rig.parts){
            auto label=FaceKey(p.meshName);
            if(pmx?(pmx_model::finish(p)!=pmx_model::Finish::Skin&&pmx_model::finish(p)!=pmx_model::Finish::Neck):
               !(label=="body"||label=="m_body"||label.starts_with("bodyskin")))continue;
            SkinLight::Body field;
            std::vector<RigPoint> adjusted;
            field.fit(p,plan,target,nullptr,chin,adjusted);
            for(size_t i=0;i<field.neck.size();++i)if(field.coverage[i]>.99f&&p.normals[i][1]>=-.35f){
                ++upright;
                if(p.vertices[i][1]>=chin-.04f)++previous;
                if(field.neck[i]!=0)++biased;
            }
        }
        std::cout<<arg-2<<" "<<rig.profile<<" samples="<<points<<" faceMm="<<low*1000
                 <<" errorMm="<<error*1000<<" weldMm="<<seamTravel*1000<<" normal="<<normalError<<" oldMask="<<previous
                 <<" biased="<<biased<<"/"<<upright<<std::endl;
        if(!points||low==100||error>.0001f||seamTravel>.007f||normalError>.0001f||biased)++failed;
    }catch(const std::exception& e){
        std::cerr<<arg-2<<" "<<e.what()<<std::endl;
        ++failed;
    }
    return failed?1:0;
}
