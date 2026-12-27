#include "../src/ExternalCloth.hpp"
#include <iostream>
#include <stdexcept>

using namespace GakuActors;
using P=RigPoint;

static void check(bool condition,const char* message){
    if(!condition)throw std::runtime_error(message);
}

struct Dress {
    static constexpr int sectors=24;
    ExternalRig rig;
    ExternalCloth cloth;
    size_t split{};
    void band(float bottom,float radius,bool reverse=false){
        auto& src=rig.parts.front();
        int start=int(src.vertices.size());
        for(int row=0;row<4;++row)for(int i=0;i<sectors;++i){
            float angle=i*6.2831853f/sectors;
            P n{std::cos(angle),0,std::sin(angle)};
            P v=ExternalCloth::mul(n,radius);
            v[1]=bottom+row*.04f;
            size_t j=src.vertices.size();
            src.vertices.push_back(v);
            src.normals.push_back(reverse?ExternalCloth::mul(n,-1):n);
            src.uv.push_back({float(i)/sectors,float(row)/4});
            cloth.parts[0].links.emplace_back(j,j);
            cloth.cloth.push_back({v,{}});
            if(!row)continue;
            int a=start+(row-1)*sectors+i,b=start+(row-1)*sectors+(i+1)%sectors;
            src.triangles.insert(src.triangles.end(),{a,a+sectors,b,b,a+sectors,b+sectors});
        }
    }
    explicit Dress(float radius=.18f,bool reverse=false){
        rig.profile="SCSP";
        rig.parts.resize(1);cloth.parts.resize(1);
        band(-.20f,.165f);
        split=cloth.cloth.size();
        band(-.14f,radius,reverse);
        cloth.posed=rig.parts[0].vertices;
        cloth.offset.resize(cloth.posed.size());
        cloth.scale=1;
        cloth.skirtLayers.prepare(rig,cloth);
    }
};

static void checkEdgeLimit(){
    for(float scale:{.5f,1.f,2.f}){
        ExternalCloth c;
        c.scale=scale;
        c.posed={{0,0,0},{.01f*scale,0,0},{0,.1f*scale,0}};
        c.faces={{0,1,2}};
        c.offset.resize(3);
        c.offset[0]={0,0,.02f*scale};
        auto original=c.offset;
        check(!c.limitStretchedEdges()&&c.offset==original,"changed a valid fitted edge");
        c.offset[0]={0,0,.06f*scale};
        auto contact=c.offset[0];
        check(c.limitStretchedEdges(),"missed a short stretched edge");
        auto d=c.sub(c.add(c.posed[0],c.offset[0]),c.add(c.posed[1],c.offset[1]));
        check(c.dot(d,d)<.000625f*scale*scale,"edge stretch persisted");
        check(c.offset[0]==contact&&c.offset[2]==P{},"changed the contact or distant corner");
        check(!c.limitStretchedEdges(),"repeated stretched edge repair");
    }
}

int main(){
    checkEdgeLimit();
    Dress d;
    auto& c=d.cloth;auto& solver=c.skirtLayers;
    check(!solver.pairs.empty(),"missed the two flounces");
    check(!solver.repair(c),"rest pose changed");
    // One sector of the cover passes behind the inner panel. Keep the
    // lower hem and the body solver's displacement unchanged.
    size_t tip=d.split+Dress::sectors;
    for(float scale:{.5f,1.f,2.f}){
        c.scale=scale;
        for(size_t i=0;i<c.posed.size();++i){
            auto p=c.cloth[i].rest;
            if(i==tip)p[0]-=.025f;
            c.posed[i]=ExternalCloth::mul({-p[2],p[1],p[0]},scale);
            c.offset[i]={0,.003f,0};
        }
        auto before=c.offset;
        check(solver.repair(c),"skipped existing crossing");
        check(c.posed[tip][2]+c.offset[tip][2]>.165f*scale,"failed to restore layer order");
        for(size_t i=0;i<d.split;++i)check(c.offset[i]==before[i],"moved the inner tier");
        check(c.offset[tip+Dress::sectors/2]==before[tip+Dress::sectors/2],"moved the opposite side");
        check(!solver.repair(c),"repeated correction on separated panels");
    }
    check(Dress(.18f,true).cloth.skirtLayers.pairs.empty(),"treated a lining as a tier");
    check(Dress(.15f).cloth.skirtLayers.pairs.empty(),"reversed authored layer order");
    check(Dress(.1655f).cloth.skirtLayers.pairs.empty(),"paired nearly coincident shells");
    d.rig.profile="PMX";solver.prepare(d.rig,c);
    check(solver.pairs.empty()&&!solver.repair(c),"modified another rig profile");
    d.rig.profile="SCSP";d.rig.parts[0].uv.clear();solver.prepare(d.rig,c);
    check(solver.pairs.empty(),"guessed layer order without UV charts");
    std::cout<<"external skirt layer checks passed\n";
}
