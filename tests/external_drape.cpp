#include "../src/ExternalCloth.hpp"
#include "../src/ExternalDrapeSource.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace GakuActors;

namespace {
using C=ExternalCloth;
using P=C::P;
using M=C::M;
constexpr M identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
RigWeight weight(int bone){
    RigWeight v{};v.index[0]=bone;v.weight[0]=1;return v;
}
ExternalPart strip(float width,float top,float bottom,float depth,int bone,float x=0){
    ExternalPart p;
    for(int row=0;row<=8;row++){
        float y=top+(bottom-top)*row/8;
        for(float s:{-1.f,1.f}){
            p.vertices.push_back({x+s*width,y,depth});
            p.skin.push_back(weight(bone));p.normals.push_back({0,0,1});
        }
        if(row){
            int a=2*row-2;
            for(int k:{a,a+2,a+1,a+1,a+2,a+3})p.triangles.push_back(k);
        }
    }
    return p;
}
struct TestDress {
    ExternalRig rig;
    RigPlan plan;
    C c;
    TestDress(std::string name="Sash",float depth=.20f,float drop=.4f,
              std::string parent="Hips",std::string profile="test"){
        rig.profile=profile;
        rig.bones={"Hips","LeftUpLeg","RightUpLeg","Skirt_0",name,"helper_end"};
        rig.parents={"Root","Hips","Hips","Hips",parent,name};
        // Separate cloth and lace sections share a bone, no common edge.
        rig.parts.push_back(strip(.26f,1.f,.54f,.16f,3));
        rig.parts.push_back(strip(.036f,1.01f,1.01f-drop,depth,4));
        rig.parts.push_back(strip(.005f,1.f,1.01f-drop,depth-.002f,5,.045f));
        rig.parts.emplace_back();
        for(int i:{1,2}){
            rig.parts.back().vertices.push_back({i==1?-.07f:.07f,.74f,0});
            rig.parts.back().skin.push_back(weight(i));
        }
    }
    void build(bool borrowed=false){
        ExternalDrapeSource original(rig);
        plan.targets={"Hips","LeftUpLeg","RightUpLeg","LeftFrontSkirt1_S","Spine"};
        plan.bones.resize(plan.targets.size());
        for(auto& b:plan.bones){b.bind=identity;b.bind[13]=-1;}
        plan.bones[1].bind[12]=.07f;plan.bones[2].bind[12]=-.07f;
        for(auto v:rig.parts[0].vertices)plan.panels.insert(v);
        for(int k:{1,2})for(auto& w:rig.parts[k].skin)w=weight(0);
        if(borrowed)for(int j:{9,10,11})rig.parts[1].skin[j]=weight(3);
        plan.drapes=original.fitted(rig);
        c.prepare(rig,plan);
        assert(!c.used.empty());
    }
    void pose(float outward,M hip=identity){
        c.scale=1;c.skin.assign(plan.targets.size(),hip);
        c.origin=C::point(hip,c.center);
        for(size_t i=0;i<c.cloth.size();++i){
            c.blend[i]=c.matrix(c.cloth[i].w);
            c.posed[i]=C::sub(C::point(c.blend[i],c.cloth[i].rest),c.origin);
            if(i<c.drape.boundary)c.offset[i]={0,0,outward*std::clamp((1-c.cloth[i].rest[1])/.24f,0.f,1.f)};
        }
        c.drape.solve(c);
    }
};
void overlapTest(){
    // The two intersection endpoints lie on edges. All vertices of
    // both triangles fall outside the other triangle.
    ExternalDrape s;
    s.projected={{-2,-.5f,0},{2,-.5f,0},{0,1,0},
                 {-2,.5f,.01f},{2,.5f,.01f},{0,-1,.01f}};
    s.lever.assign(6,.05f);
    auto a=s.overlap({0,1,2},{3,4,5},0);
    assert(a>.199f&&a<.23f);
    assert(std::abs(s.overlap({2,1,0},{5,4,3},0)-a)<1.e-6f);
    assert(s.overlap({3,4,5},{0,1,2},0)==0);
    assert(s.overlap({0,1,2},{4,4,5},0)==0);
}
void probe(const std::string& name,float height,bool compact){
    TestDress x(name,.20f,height);
    x.build();
    auto& c=x.c;
    auto& dd=c.drape;
    assert(dd.ribbons.size()==1);
    const auto& band=dd.ribbons[0];
    assert(band.compact==compact);
    assert(c.parts[1].links.size()==18&&c.parts[2].links.size()==18);
    x.pose(0);
    assert(band.peak==0);
    x.pose(compact?.14f:.105f);
    assert(band.peak>.02f&&band.peak<.25f);
    auto pose=c.offset;
    for(auto [j,i]:c.parts[0].links)assert(i<dd.boundary);
    for(int p:{1,2}){
        const auto& points=c.parts[p].links;
        assert(C::dot(pose[points[8].second],pose[points[8].second])>.00002f);
    }
    assert(dd.required(band)<1.e-4f);
    for(auto f:band.faces)for(int k=0;k<3;++k){
        auto i=f[k],j=f[(k+1)%3];
        auto u=C::sub(c.cloth[i].rest,c.cloth[j].rest);
        auto v=C::add(u,C::sub(c.offset[i],c.offset[j]));
        float ratio=C::dot(v,v)/C::dot(u,u);
        assert(.95f<ratio&&ratio<1.05f);
    }
    M mobile{0,0,-1.25f,0, 0,1.25f,0,0, 1.25f,0,0,0, 8,-2,23,1};
    x.pose(compact?.14f:.105f,mobile);
    for(auto i:band.nodes){
        auto d=C::sub(pose[i],c.offset[i]);
        assert(C::dot(d,d)<1.e-9f);
    }
    x.pose(0,mobile);
    for(auto i:band.nodes)assert(c.offset[i]==P{});
}
void attachments(){
    TestDress x("Spine_Bow_A0");
    // The belt centre and both ends are one connected fabric strip.
    // The carrier can lend a skirt bone to only a few corners.
    for(int j=5;j<10;++j)x.rig.parts[1].skin[j]=weight(0);
    x.build(true);
    auto& dd=x.c.drape;
    assert(dd.ribbons.size()==1&&x.c.faces.size()==16);
    auto& r=dd.ribbons.front();
    assert(r.nodes.size()==36&&r.faces.size()==32);
    std::set<size_t> found;
    for(auto [j,i]:x.c.parts[1].links){
        assert(i>=dd.surfaceEnd&&found.insert(j).second);
    }
    assert(found.size()==18);
    P p{0,.855f,.2f};
    float gap=dd.bindClearance(p,x.c,r.branch);
    assert(.039f<gap&&gap<.041f);
    std::fill(dd.sourceBranch.begin(),dd.sourceBranch.end(),r.branch);
    assert(dd.bindClearance(p,x.c,r.branch)>1);
    assert(dd.bindClearance(p,x.c,r.branch+1)<.041f);
    // A real garment panel and the actual spine hierarchy remain distinct.
    x.plan.panels.insert(x.rig.parts[1].vertices[3]);
    auto mixed=ExternalDrape::classify(x.rig.parts[1],x.plan);
    for(size_t j=0;j<18;++j)assert(!mixed.owns(j));
    TestDress chest("Spine_Bow_A0",.2f,.4f,"Spine2");
    chest.rig.bones.push_back("Spine2");chest.rig.parents.push_back("Hips");
    chest.build();assert(chest.c.drape.ribbons.empty());
}
void mixedShell(){
    // A small closed decorative volume with a single skirt-dominant
    // vertex. Duplicate corners at the UV seam must weld before testing
    // whether the support is closed.
    TestDress x("Bow");
    auto& p=x.rig.parts[1];
    p=ExternalPart{};
    auto push=[&](P v){p.vertices.push_back(v);p.skin.push_back(weight(4));p.normals.push_back({0,0,1});};
    push({0,1.f,.25f});push({0,.64f,.25f});
    for(int j=0;j<20;++j){
        float a=6.2831853f*j/20.f;
        push({.07f*std::sin(a),.82f,.25f+.07f*std::cos(a)});
    }
    push(p.vertices[2]);
    for(int j=2;j<22;++j)for(int k:{0,j,j+1,1,j+1,j})p.triangles.push_back(k);
    p.skin[0]=weight(3);
    x.plan.panels.insert(p.vertices[0]);
    x.build();
    auto& dd=x.c.drape;
    assert(dd.boundary==18&&dd.ribbons.size()==1);
    assert(dd.ribbons.front().faces.size()==56);
    assert(x.c.parts[1].links.size()==23);
    for(auto [j,k]:x.c.parts[1].links)assert(k>=dd.surfaceEnd);
    auto owns=[&](){return ExternalDrape::classify(p,x.plan).owns(0);};
    assert(owns());
    auto tri=p.triangles;
    p.triangles.resize(tri.size()-3);
    assert(!owns());
    p.triangles=tri;
    p.triangles.insert(p.triangles.end(),tri.begin(),tri.begin()+3);
    assert(!owns());
    p.triangles=tri;
    p.skin[0]=weight(1);assert(!owns());
    p.skin[0]=weight(0);
    x.plan.panels.insert(p.vertices[1]);assert(!owns());
}
void hingeTravel(){
    // A shallow contact close to a clasp pivot should not cost a large
    // rotation of the entire ornament.
    ExternalDrape d;
    ExternalDrape::Part r;
    r.right={1,0,0};r.along={0,1,0};r.normal={0,0,1};
    r.drop=.10f;r.compact=true;
    r.nodes={0,1,2};r.faces={{0,1,2}};r.outer={2};
    r.tree.push_back({0,1,1,0});
    d.projected={{-.01f,.002f,-.10f},{.01f,.002f,-.10f},{0,.012f,-.10f},
                 {-1,-1,-.09f},{1,-1,-.09f},{0,1,-.09f}};
    d.local=d.projected;
    d.lever.assign(6,1.f);
    d.active.push_back({{3,4,5},d.boxOf({3,4,5}),false});
    assert(d.required(r)>.009f);
    d.hinge(r,P{});
    assert(r.angle<.02f&&r.shift>.009f&&r.shift<.012f);
    assert(d.required(r)==0);
}
void palette(){
    // More than four bones in the smoothing neighbourhood. No driver
    // may pop out when the fourth and fifth exchange order.
    ExternalDrape::Candidate src;
    for(int k=0;k<6;k++){
        src.rest.push_back({float(k)*.002f,float(k%2)*.012f,0});
        src.skin.push_back(weight(k));
    }
    src.faces={{0,1,2},{2,1,3},{2,3,4},{4,3,5}};
    ExternalDrape::Part q;
    q.drop=.31f;
    ExternalDrape::fitWeights(q,src,0);
    assert(q.relaxed.size()==6);
    for(auto [i,first,last]:q.relaxed){
        assert(i<6&&last-first==6);
        float total=0;
        for(auto k=first;k<last;++k){
            assert(q.weights[k].first==int(k-first)&&q.weights[k].second>.15f);
            total+=q.weights[k].second;
        }
        assert(std::abs(total-1.f)<1.e-5f);
    }
}
void gradientFalloff(){
    // A steep seam joins a wide panel. Its next row lies beyond 15 cm,
    // while the tip sits outside the support of the Gaussian.
    ExternalDrape::Candidate src;
    src.rest={{0,0,0},{.012f,0,0},{0,.01f,0},{.19f,.01f,0},{.4f,.06f,0}};
    src.skin={weight(0),weight(1),weight(1),weight(1),weight(1)};
    src.faces={{0,1,2},{2,1,3},{2,3,4}};
    ExternalDrape::Part q;
    q.drop=.40f;
    ExternalDrape::fitWeights(q,src,13);
    assert(q.relaxed.size()==4);
    auto [i,first,last]=q.relaxed.back();
    assert(i==16&&last-first==2);
    assert(q.weights[first].first==0&&q.weights[first].second>0&&q.weights[first].second<.1f);
    assert(std::abs(q.weights[first].second+q.weights[first+1].second-1.f)<1.e-5f);
}
void crease(){
    // The strip can contain a long skinny edge across two coarse rows.
    // Keep the original shallow pleat while relieving a new sharp fold.
    std::vector<P> points{{0,0,0},{.19f,0,0},{.12f,.018f,0},{.007f,-.009f,.005f}};
    std::vector<ExternalDrape::Face> faces{{0,1,2},{1,0,3}};
    ExternalDrape::Flex fx;
    fx.setup(points,faces);
    assert(!fx.relax(points,0));
    auto rest=points;
    points[3]={.007f,.002f,.010f};
    auto angle=[&]{
        auto axis=C::sub(points[1],points[0]);
        auto u=C::cross(axis,C::sub(points[2],points[0]));
        auto v=C::cross(C::sub(points[3],points[0]),axis);
        return C::dot(u,v)/std::sqrt(C::dot(u,u)*C::dot(v,v));
    };
    assert(angle()<0&&fx.relax(points,0)&&angle()>.2f);
    assert(C::dot(C::sub(points[3],rest[3]),C::sub(points[3],rest[3]))<.0002f);
    TestDress x;
    x.build();
    x.pose(.28f);
    auto& dd=x.c.drape;
    auto& band=dd.ribbons.front();
    assert(band.angle>1.f&&dd.clearance(band)<.0001f);
    x.pose(0);
    for(auto i:band.nodes)assert(x.c.offset[i]==P{});
}
void sourceBows(){
    // A detached bow has a unique supporting panel in the skin data.
    // Other roots share the same prefix but must share a knot as well.
    ExternalRig rig;
    rig.bones={"Hips","Skirt_A0","skirtRibbon_R0","waistRibbonF_LA0","waistRibbonF_RB0","Skirt_B0"};
    rig.parents={"Root","Hips","","","","Hips"};
    rig.origins.resize(rig.bones.size());
    rig.origins[4][0]=.012f;
    auto& src=rig.parts.emplace_back();
    src.vertices={{0,0,0},{.1f,0,0},{.2f,0,0}};
    src.skin={weight(2),weight(3),weight(4)};
    auto& w=src.skin[0];
    w.weight[0]=.7f;w.weight[1]=.3f;w.index[1]=1;
    auto marks=ExternalDrapeSource(rig).fitted(rig);
    assert(marks.overlays.size()==2&&marks.overlays.contains(1)&&marks.overlays.contains(3));
    assert(marks.ornaments.at(src.vertices[0]).first==1);
    assert(marks.ornaments.at(src.vertices[2]).first==3);
    w.weight[1]=.2f;w.weight[2]=.1f;w.index[2]=5;
    rig.origins[4][0]=.05f;
    auto separate=ExternalDrapeSource(rig).fitted(rig);
    assert(separate.overlays.empty()&&!separate.ornaments.contains(src.vertices[0]));
    assert(separate.ornaments.at(src.vertices[2]).first==4);
    rig.origins[4][0]=0;rig.parents[4]="waistRibbonF_LA0";
    assert(ExternalDrapeSource(rig).fitted(rig).overlays.empty());
}
void panelBow(){
    auto panels=[](TestDress& x){
        for(int p:{1,2})for(auto v:x.rig.parts[p].vertices)x.plan.panels.insert(v);
    };
    TestDress x("skirtRibbon_R0",.20f,.4f,"Skirt_0");
    panels(x);
    // A fully rigid last row has no intermediate hem weights.
    auto& skirt=x.rig.parts[0];
    ExternalPart edge;
    edge.vertices={skirt.vertices[1],skirt.vertices[0],{0,1.04f,.16f}};
    edge.skin={weight(3),weight(3),weight(0)};
    edge.normals.assign(3,P{0,0,1});edge.triangles={0,1,2};
    x.rig.parts.push_back(edge);
    x.build();
    auto& d=x.c.drape;
    assert(x.plan.drapes.overlays.contains(3));
    assert(x.c.faces.size()==16&&d.ribbons.size()==1&&d.overlayRim.size()==1);
    auto& r=d.ribbons.front();
    assert(r.overlay&&r.nodes.size()==36);
    x.pose(0);assert(r.peak==0);
    x.pose(.10f);assert(r.peak>.02f&&d.required(r)<1.e-4f);
    for(auto f:r.faces)for(int k=0;k<3;k++){
        auto a=f[k],b=f[(k+1)%3];
        auto u=C::sub(x.c.cloth[a].rest,x.c.cloth[b].rest);
        auto v=C::add(u,C::sub(x.c.offset[a],x.c.offset[b]));
        assert(std::abs(C::dot(u,u)-C::dot(v,v))<1.e-6f);
    }
    x.pose(0);for(auto i:r.nodes)assert(x.c.offset[i]==P{});
    TestDress hanging("skirtRibbon_L0",.20f,.4f,"Skirt_0");
    hanging.rig.parts[0]=strip(.05f,1.f,.54f,.16f,3);
    for(int part:{1,2})for(auto& p:hanging.rig.parts[part].vertices)p[1]-=.08f;
    panels(hanging);hanging.build();
    auto& mounted=hanging.c.drape;
    assert(mounted.ribbons.size()==1&&!mounted.ribbons.front().anchors.empty());
    auto& bow=mounted.ribbons.front();
    auto normal=bow.normal;
    hanging.pose(.06f);
    assert(bow.peak>.01f&&bow.normal==normal);
    auto raised=hanging.c.offset;
    hanging.pose(.06f);assert(raised==hanging.c.offset);
    hanging.pose(0);
    for(auto j:bow.nodes)assert(hanging.c.offset[j]==P{});
    TestDress inside("skirtRibbon_R0",.13f,.4f,"Skirt_0");
    panels(inside);inside.build();
    assert(inside.c.drape.ribbons.empty()&&inside.c.faces.size()==48);
    TestDress alone("skirtRibbon_R0",.20f,.4f,"Skirt_0");
    alone.rig.parts[0]=ExternalPart{};
    alone.c.continuous=true;
    panels(alone);alone.build();
    assert(alone.c.continuous&&alone.c.faces.size()==32&&alone.c.drape.ribbons.empty());
}
void clasp(){
    C c;c.hip=0;c.skin={identity};
    auto& d=c.drape;
    for(P p:{P{0,0,.12f},P{0,-.22f,.2f},P{0,.02f,.11f}})c.cloth.push_back({p,{}});
    d.boundary=2;
    d.overlayRim={{0,1,2}};
    ExternalDrape::Candidate q;
    std::set<size_t> rim;
    q.rest={{.1f,.02f,.11f}};
    assert(!d.fitClasp(c,q,rim)&&rim.empty());
    q.rest={{0,.03f,.135f}};
    assert(d.fitClasp(c,q,rim)&&rim.size()==1);
    d.fitBand(c,rim);
    assert(d.waistband.size()==1);
    c.posed={{0,0,.12f},{0,-.22f,.2f}};
    c.offset={{.015f,.05f,.025f},{0,.05f,.02f}};
    auto hem=c.offset[1];
    d.supportBand(c);
    assert(c.offset[0][0]==.015f&&c.offset[0][2]==.025f);
    assert(c.offset[0][1]<0&&c.offset[1]==hem);
    auto result=c.offset;d.supportBand(c);
    assert(std::abs(c.offset[0][1]-result[0][1])<1.e-6f);
    ExternalDrape::Part r;
    r.clasp=r.overlay=true;r.drop=.1f;r.nodes={0,1,2};r.faces={{0,1,2}};r.outer={2};
    r.tree.push_back({0,1,1,0});
    d.projected={{-.01f,0,0},{.01f,0,0},{0,.01f,0},
                 {-1,-1,.01f},{1,-1,.01f},{0,1,.01f}};
    d.local=d.projected;d.lever.assign(6,1.f);
    d.active.push_back({{3,4,5},d.boxOf({3,4,5}),false});
    d.liftOverlay(r,P{},c);
    assert(r.angle==0&&r.shift>.01f&&r.shift<.012f);
    for(auto i:r.nodes){
        assert(d.projected[i][1]==d.local[i][1]&&d.projected[i][2]==r.shift);
    }
}
void excluded(){
    for(auto label:{"hair_02","tail_R","TITE_B","Skirt_04","Arm_R","Spine1","Leg_Pendant"}){
        TestDress x(label);
        x.build();
        assert(x.c.drape.ribbons.empty());
    }
    for(auto sample:{TestDress("Sash",.13f),TestDress("Sash",.2f,.027f),
                     TestDress("Ornament",.20f,.4f,"LeftUpLeg"),
                     TestDress("Other",.20f,.4f,""),
                     TestDress("Sash",.20f,.4f,"Hips","PMX")}){
        sample.build();assert(sample.c.drape.ribbons.empty());
        assert(sample.c.parts[1].links.empty()&&sample.c.parts[2].links.empty());
    }
    TestDress missing("obi_LA0",.20f,.4f,"");
    missing.build();assert(missing.c.drape.ribbons.size()==1);
    TestDress cycle("Ribbon");
    cycle.rig.parents[4]="helper_end";
    cycle.build();assert(cycle.c.drape.ribbons.empty());
}
}
int main(){
    overlapTest();
    probe("waist_accessory",.40f,false);
    probe("ribbon",.138f,true);
    attachments();
    mixedShell();
    hingeTravel();
    palette();
    gradientFalloff();
    crease();
    sourceBows();
    panelBow();
    clasp();
    excluded();
    std::cout<<"Waist drapes, layered overlap, rigid props, rotation and exclusions passed.\n";
}
