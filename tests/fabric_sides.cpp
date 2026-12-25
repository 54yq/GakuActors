#include "ExternalFabric.hpp"
#include <cassert>
using namespace GakuActors;
int main(){
    ExternalPart p;
    p.vertices={{0,0,0},{1,0,0},{0,1,0}};
    p.normals.assign(3,{0,0,1});p.uv={{0,0},{1,0},{0,1}};
    p.skin.resize(3);p.skin[2].weight[0]=1;
    p.triangles={0,1,2};p.morphs.push_back({"test",p.vertices});
    ExternalCloth c;
    ExternalCloth::Panel panel;
    panel.links={{0,0},{1,1},{2,2}};panel.count=3;
    auto closed=p;closed.vertices.push_back({0,0,1});
    closed.triangles={0,1,2,1,0,3,2,1,3,0,2,3};
    assert(FabricSides::openTriangles(closed).empty());
    auto twin=p;twin.triangles={0,1,2,2,1,0};
    assert(FabricSides::openTriangles(twin).empty());
    FabricSides sides;
    std::vector<unsigned char> mask{1,2,3};
    sides.append(p,&panel,c,&mask);
    assert(mask.size()==6&&mask[4]==3);
    assert(sides.added==1&&panel.count==6&&panel.links.size()==6);
    assert(p.vertices[4]==p.vertices[2]&&p.uv[4]==p.uv[2]&&p.normals[4][2]==-1);
    assert(p.morphs[0].delta[4]==p.vertices[2]&&p.skin[4].weight[0]==1);
    std::vector<ExternalCloth::Panel::T> tangents(6,{0,0,1,1});
    panel.prepareFrames(p,p.normals,tangents);
    auto v=p.vertices,n=p.normals;
    v[2]=v[4]={0,0,1};
    panel.updateFrames(v.data(),n.data(),tangents.data(),false);
    assert(n[0][1]<-.999f&&n[3][1]>.999f&&tangents[0][1]<-.999f&&tangents[0][3]==1);
    panel.updateFrames(v.data(),n.data(),tangents.data(),true);
    assert(n==p.normals&&tangents[0][2]==1);
    ExternalRig rig;rig.parts.resize(1);
    rig.parts[0].normals={{0,0,-1},{0,0,1},{0,0,1}};
    c.cloth={{{0,0,.12f},{}},{{0,0,.124f},{}},{{0,0,.2f},{}}};
    c.parts.resize(1);c.parts[0].links={{0,0},{1,1},{2,2}};
    c.pairLayers(rig);
    assert(c.layers.size()==1&&c.layers[0].inner==0&&c.layers[0].outer==1);
    auto lined=p;lined.triangles.resize(3);
    FabricSides lining;lining.append(lined,&c.parts[0],c);
    assert(!lining.added);
    c.posed={{0,0,.12f},{0,0,.124f}};c.offset={{0,0,.03f},{.01f,0,.01f}};
    c.blend.resize(2);c.blend[1][10]=1;
    c.preserveLayers();
    assert(c.offset[1][2]>.029f&&c.offset[1][0]==.01f&&c.offset[0][2]==.03f);
    auto stable=c.offset;c.preserveLayers();
    assert(std::abs(stable[1][2]-c.offset[1][2])<1.e-6f);
}
