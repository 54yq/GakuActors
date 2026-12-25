#include "ExternalLiveSurface.hpp"
#include <cassert>
using namespace GakuActors;

// A narrow web, a UV split on the adjoining face and a separate fingertip.
static void check(bool left,bool adjacent,bool opposing,bool bare,bool narrow){
    ExternalPart p;
    p.vertices={{0,0,0},{.014f,0,0},{.014f,narrow?.0004f:.006f,0},
                {.014f,0,0},{.014f,-.005f,0},{.020f,0,0},
                {.03f,0,0},{.04f,0,0},{.03f,.01f,0},
                {.05f,0,0},{.06f,0,0},{.05f,.01f,0}};
    RigPlan plan;
    std::string prefix=left?"LeftHand":"RightHand";
    plan.targets={prefix,prefix+"Middle1",prefix+(adjacent?"Ring1":"Pinky1"),prefix+"Middle3"};
    OutlineStream hull;
    for(int k=0;k<12;++k){
        p.triangles.push_back(k);
        p.skin.push_back({{1},{k==1||k==3?1:k==2?2:k>=9?3:0}});
        p.normals.push_back({0,0,1});
        hull.tangents.push_back({0,0,1,1});
    }
    hull.tangents[1]=hull.tangents[3]={0,1,0,1};
    hull.tangents[2]={0,opposing?-1.f:1.f,0,1};
    std::vector<std::array<unsigned char,4>> colors(12,{81,0,0x83,144});
    colors[1][2]=0x80;
    std::vector<unsigned char> mask(12,bare);
    std::vector<RigPoint> normals;
    std::vector<float> coverage;
    auto hits=FitHandLight(p,plan,&mask,hull,12,colors,normals,coverage);
    assert(hits==(bare?12u:0u));
    bool guard=bare&&adjacent&&opposing&&narrow;
    assert(colors[1][2]==0x80);
    assert(colors[2][2]==(guard?0x80:bare?0x8a:0x83));
    assert(colors[3][2]==colors[2][2]);
    assert(colors[0][2]==(bare&&!guard?0x8c:0x83));
    assert(colors[5][2]==colors[0][2]);
    assert(colors[6][2]==(bare?0x8c:0x83)&&colors[9][2]==0x83);
    for(auto c:colors)assert(c[0]==81&&c[1]==0&&c[3]==144);
}
static void checkPalmBridge(bool thin,bool reversed){
    ExternalPart p;
    p.vertices={{0,0,0},{1,0,0},{1,.02f,0},{.5f,thin?.1f:1.f,0},
                {-3,0,0},{-5,0,0},{-6,1,0}};
    // First ring includes 0 and 3. The long face runs out to 4.
    p.triangles={0,1,2, 0,3,1, 0,4,3, 4,5,6};
    if(reversed)std::reverse(p.triangles.begin(),p.triangles.end());
    OutlineStream hull;
    hull.tangents.assign(7,{0,0,1,1});
    hull.tangents[1]={0,1,0,1};hull.tangents[2]={0,-1,0,1};
    std::vector<unsigned char> hand{22,18,20,18,16,16,16};
    std::vector<std::array<unsigned char,4>> colors(7,{81,0,0x8c,144});
    GuardWebOutline(p,hull,hand,colors);
    assert(colors[4][2]==(thin?0x80:0x8c));
    assert(colors[3][2]==(thin?0x80:0x83));
    assert(colors[5][2]==0x8c&&colors[6][2]==0x8c);
}
int main(){
    for(int i=0;i<4;++i)checkPalmBridge(i&1,i&2);
    for(int mask=0;mask<32;++mask)check(mask&1,mask&2,mask&4,mask&8,mask&16);
}
