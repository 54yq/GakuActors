#include "ExternalSourceScale.hpp"
#include <cassert>
using namespace GakuActors;
using namespace GakuActors::SourceScale;
int main(){
    Pivots input{{"Head",{0,.9f,0}},{"LeftFoot",{-.04f,.10f,0}},{"RightFoot",{.04f,.10f,0}},
                 {"LeftHand",{.33f,.78f,0}},{"RightHand",{-.33f,.78f,0}}};
    auto target=input;
    for(auto& [name,p]:target){p[0]*=-1.6f;p[1]=p[1]*1.6f-.06f;}
    auto close=[](float a,float b){assert(std::abs(a-b)<.00001f);};
    close(factor(input,target),1.6f);
    close(factor(target,target),1.f);
    auto bad=input;
    bad.at("Head")[1]=.1f;
    close(factor(bad,target),1.f);
    bad=input;
    bad.at("RightHand")[0]=0;
    close(factor(bad,target),1.f);
    ExternalRig rig;
    rig.origins={{.01f,.5f,.1f},{.01f,.5f,.1f}};
    auto& part=rig.parts.emplace_back();
    part.vertices={{.01f,.5f,.1f}};
    part.normals={{0,1,0}};
    part.morphs.push_back({"smile",{{0,.002f,0}}});
    for(auto profile:{"SCSP","MLTD","CGSS","UMA","PMX","Humanoid"}){
        rig.profile=profile;
        close(normalize(rig,input,target),1.f);
        close(part.vertices[0][1],.5f);
    }
    rig.profile="SEKAI";
    close(normalize(rig,input,target),1.6f);
    for(auto& p:rig.origins)assert(p==part.vertices[0]);
    close(part.vertices[0][1],.8f);
    close(part.normals[0][1],1.f);
    close(part.morphs[0].delta[0][1],.0032f);
    close(normalize(rig,input,target),1.f);
    close(part.vertices[0][1],.8f);
}
