#include "ExternalLiveFace.hpp"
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

int main(){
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
