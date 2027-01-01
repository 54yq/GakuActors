#include "../src/ExternalHairRoots.hpp"
#include <cmath>
#include <iostream>
using namespace GakuActors;

namespace {
const std::map<std::string,int> ids{{"Head",1},{"Neck",2},{"Spine2",3}};
ExternalPart scalp(const ExternalPart& p){
    ExternalPart other;
    other.meshName="backHair";other.texture="hair.png";
    other.vertices={{p.vertices.empty()?-.095f:p.vertices[0][0],.048f,-.029f}};
    other.skin={{{1.f},{1}}};
    return other;
}
void fit(ExternalPart& p,const ExternalPart& other){
    ExternalHairRoots::fit(p,ids,-.105f,{},.112f,{other},
                          [](auto& row){return row.meshName=="backHair";});
}
float share(const RigWeight& w,int bone){
    for(int i=0;i<4;++i)if(w.index[i]==bone)return w.weight[i];
    return 0;
}
bool same(const RigWeight& a,const RigWeight& b){
    for(int j=0;j<4;++j)if(a.weight[j]!=b.weight[j]||a.index[j]!=b.index[j])return false;
    return true;
}
// Signed projected area of a narrow root triangle in the turned head's frame.
// The two torso drivers remain in the original frame.
float area(const ExternalPart& p,float turn){
    RigPoint v[3];
    for(int i=0;i<3;++i){
        v[i]=p.vertices[i];
        float relative=std::cos(turn)*v[i][0]-std::sin(turn)*v[i][2];
        v[i][0]=std::lerp(relative,v[i][0],share(p.skin[i],1));
    }
    return (v[1][0]-v[0][0])*(v[2][1]-v[0][1])-(v[1][1]-v[0][1])*(v[2][0]-v[0][0]);
}
}
int main(){
    ExternalPart lock;
    lock.meshName="backHair";lock.texture="hair.png";
    lock.vertices={{-.095f,.048f,-.03f},{-.098f,.061f,-.03f},{-.099f,.075f,-.03f},
                   {-.12f,-.18f,-.1f},{-.095f,.048f,-.03f},{-.1f,-.04f,-.1f},
                   {-.1f,-.04f,-.12f},{-.1f,.020f,-.04f}};
    lock.skin={{{.84f,.13f,.03f},{1,2,3}},{{.86f,.12f,.02f},{1,2,3}},
               {{.93f,.06f,.01f},{1,2,3}},{{.7f,.3f},{4,3}},
               {{.84f,.13f,.03f},{1,2,3}},{{.5f,.3f,.2f},{3,4,2}},
               {{.4f,.3f,.2f,.1f},{3,4,2,5}},{{1.f},{1}}};
    auto original=lock;
    for(int sign:{1,-1}){
        auto p=original;
        for(auto& v:p.vertices)v[0]*=float(sign);
        if(area(p,0)*area(p,sign*.8f)>=0)return 1;
        auto before=p.vertices;
        fit(p,scalp(p));
        if(area(p,0)*area(p,sign*.8f)<=0||p.vertices!=before)return 2;
        if(!same(p.skin[0],p.skin[4])||!same(p.skin[3],original.skin[3]))return 3;
        if(share(p.skin[5],4)!=.3f||!same(p.skin[6],original.skin[6])||
           !same(p.skin[7],original.skin[7]))return 4;
        for(auto& w:p.skin){
            float sum=0,prev=1;
            for(float v:w.weight){
                if(!(v>=0&&v<=prev))return 5;
                prev=v;sum+=v;
            }
            if(std::abs(sum-1)>.00001f)return 6;
        }
    }
    for(int mode=0;mode<9;++mode){
        auto p=original;
        auto other=scalp(p);
        if(mode==0)for(auto& v:p.vertices)v[1]=.08f; // cropped fringe
        if(mode==1)for(auto& w:p.skin)w={{.7f,.3f},{1,4}}; // head and Swing only
        if(mode==2)p.attachment=ExternalPart::Attachment::Wings;
        if(mode==3)p.vertices.clear();
        if(mode==4)other.vertices[0][0]+=.04f;
        if(mode==5)other.texture="different.png";
        if(mode==6)other.skin[0]={{.7f,.3f},{1,2}};
        if(mode==7)other.meshName="face";
        if(mode==8)other={};
        auto before=p.skin;
        fit(p,other);
        for(size_t i=0;i<before.size();++i)if(!same(before[i],p.skin[i]))return 7;
    }
    std::cout<<"hair roots: mirrored turns, seam, tip, Swing, rigid and excluded cases passed\n";
}
