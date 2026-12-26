// Paired stress test for supported PMX hair. No model or material names.
#include "PmxStage.hpp"
#include "ExternalStrands.hpp"
#include <nlohmann/json.hpp>
#include <directxmath.h>
#include <iostream>
using namespace GakuActors;
using namespace DirectX;
using J=nlohmann::json;
static RigMatrix around(const RigMatrix& bind,float pitch,float yaw,float roll){
    XMFLOAT4X4 a(bind.data());
    auto p=XMMatrixInverse(nullptr,XMLoadFloat4x4(&a)).r[3];
    auto m=XMMatrixTranslationFromVector(-p)*XMMatrixRotationRollPitchYaw(pitch,yaw,roll)*
           XMMatrixTranslationFromVector(p);
    XMStoreFloat4x4(&a,m);
    RigMatrix result;
    std::memcpy(result.data(),&a,sizeof(a));
    return result;
}
static std::set<std::pair<int,size_t>> hits(ExternalStrands& s){
    std::set<std::pair<int,size_t>> out;
    int id=0;
    for(auto shell:{&s.torso,&s.sleeves,&s.rollShell}){
        ++id;
        if(shell->tree.empty())continue;
        for(size_t i=0;i<shell->samples.size();++i){
            auto& a=shell->samples[i];
            shell->points[i]=s.point(s.matrix(a.w),a.rest);
        }
        for(size_t i=shell->tree.size();i-->0;)shell->refit(i);
        shell->crossings(s,s.scale);
        for(size_t i=0;i<shell->locks.size();++i){
            auto& t=shell->locks[i];
            if(shell->hit(0,t,shell->bounds(shell->moved,t),14,s.scale))out.emplace(id,i);
        }
    }
    return out;
}
static void fittedHead(){
    ExternalRig rig;
    rig.profile="PMX";rig.bones={"Head","LeftArm"};
    rig.origins={{0,1.14f,.05f},{-.12f,1,.01f}};
    RigPlan plan;
    plan.targets={"Spine2","Head","Neck","LeftArm","RightArm","LeftForeArm"};
    RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    plan.bones.assign(plan.targets.size(),TargetBone{identity});
    auto pivot=[&](int k,float x,float y){plan.bones[k].bind[12]=-x;plan.bones[k].bind[13]=-y;};
    pivot(1,0,1.1f);pivot(3,-.112f,1);pivot(4,.112f,1);pivot(5,-.35f,1);
    auto& hair=rig.parts.emplace_back();
    hair.pmxSurface=ExternalPart::PmxSurface::Hair;
    hair.vertices={{0,1.08f,.12f},{0,1.10f,.12f},{.01f,1.09f,.12f}};
    hair.triangles={0,1,2};
    hair.skin.assign(3,RigWeight{{.5f,.25f,.25f,0},{1,0,2,0}});
    hair.pmxHead={{.75f,0,.08f},{.5f,0,.08f},{.75f,.01f,.08f}};
    auto& body=rig.parts.emplace_back();
    body.vertices={{0,1,0},{0,.95f,0},{.03f,1,0}};
    body.triangles={0,1,2};
    body.skin.assign(3,RigWeight{{1},{0}});
    body.vertices.insert(body.vertices.end(),12,RigPoint{-.2f,1,.02f});
    body.skin.insert(body.skin.end(),12,RigWeight{{1},{3}});
    ExternalStrands s;s.prepare(rig,plan);
    if(s.yawMass.size()!=3||s.yawMass[0]!=.25f||s.yawMass[1]!=0)
        throw std::runtime_error("neck or chest ownership changed");
    s.skin.assign(plan.targets.size(),identity);
    auto fitted=identity;fitted[13]=-1.14f;fitted[14]=-.04f;
    s.skin[1]=around(fitted,0,.25f,0);
    s.solve();
    for(int i=0;i<3;i++){
        auto x=s.cloth[i].rest;
        auto actual=s.point(s.blend[i],s.add(x,s.offset[i]));
        auto expected=s.add(x,s.mul(s.sub(s.point(s.skin[1],x),x),rig.parts[0].pmxHead[i].mass));
        auto diff=s.sub(actual,expected);
        if(s.dot(diff,diff)>1.e-12f)throw std::runtime_error("fitted head motion");
    }
    for(auto& h:rig.parts[0].pmxHead)h.mass=.5f;
    ExternalStrands control;control.prepare(rig,plan);
    if(!control.used.empty())throw std::runtime_error("unmodified short hair activated");
}
static void guard(){
    fittedHead();
    ExternalStrands s;
    RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    s.scale=1;s.yawHead=1;s.yawSpine=0;
    s.skin={identity,around(identity,0,.3f,0)};
    RigWeight w{};w.weight[0]=1;
    s.cloth={{{0,0,.1f},w},{{0,.02f,.1f},w},{{0,0,.12f},w}};
    s.blend.assign(3,identity);s.offset.resize(3);s.correction.resize(3);s.yawMass.assign(3,1);
    auto contact=[](RigPoint,RigPoint,RigPoint&){return 0.f;};
    s.followYaw(contact);
    if(s.offset[0][0]<.02f)throw std::runtime_error("missing yaw");
    s.offset.assign(3,{});
    s.yawMiddle=0;s.yawSpine=2;s.used.insert(0);s.skin.push_back(s.skin[1]);
    s.followYaw(contact);
    if(s.offset[0][0]<.02f)throw std::runtime_error("lost secondary support");
    s.yawMiddle=-1;s.yawSpine=0;s.skin.pop_back();
    auto& shell=s.torso;
    shell.points={{.01f,.005f,.08f},{.06f,.005f,.08f},{.03f,.005f,.14f}};
    for(auto p:shell.points)shell.samples.push_back({p,w});
    shell.shell.push_back({0,1,2});shell.locks=shell.shell;shell.moved.resize(3);
    shell.build(0,1);
    auto travel=s.travelLimit(shell,{.03f,0,.1f},{.03f,.01f,.1f},.0001f);
    if(!(travel>.48f&&travel<.5f))throw std::runtime_error("thin surface tunnelling");
    if(s.travelLimit(shell,{0,0,.1f},{0,.01f,.1f},.0001f)!=1)throw std::runtime_error("false crossing");
    if(hits(s).empty())throw std::runtime_error("invalid collision control");
    s.offset.assign(3,{});
    if(!hits(s).empty())throw std::runtime_error("invalid baseline");
    s.followYaw(contact);
    if(!hits(s).empty())throw std::runtime_error("failed to reject new crossing");
}
int wmain(int argc,wchar_t** argv)try{
    guard();
    const bool stageMode=argc==4&&std::wstring_view(argv[3])==L"--stage";
    if(!stageMode&&argc!=3)return 2;
    TargetRig target;
    auto data=J::parse(std::ifstream(std::filesystem::path(argv[1])));
    for(auto& [name,x]:data.items())target[name].bind=x.get<RigMatrix>();
    if(stageMode){
        pmx_model::SourceTables tab;
        pmx_model::DisplayRest display;
        auto rig=pmx_model::read(argv[2],nullptr,&tab,&display);
        pmx_model::Stage stage;
        auto plan=stage.bind(rig,target,nullptr,tab,display);
        ExternalStrands locks;locks.prepare(rig,plan);
        size_t tests=0,corrected=0,initial=0,final=0;
        for(float yaw:{-.55f,0.f,.55f})for(float pitch:{-.35f,0.f,.55f})for(float arm:{0.f,1.2f}){
            std::vector<RigMatrix> carrier;
            for(size_t i=0;i<stage.native.size();++i){
                auto& name=plan.targets[i];
                bool head=name=="Head"||name.find("Hair")!=name.npos||name.find("Ear")!=name.npos;
                float roll=name.starts_with("LeftArm")?arm:name.starts_with("RightArm")?-arm:0.f;
                auto& bind=target.at(head?"Head":name).bind;
                carrier.push_back(around(bind,head?pitch:0,head?yaw:0,roll));
            }
            auto skin=stage.evaluate(carrier);
            ++tests;
            if(locks.used.empty())continue;
            for(int i:locks.used)locks.skin.at(i)=skin.at(i);
            auto original=locks.skin;
            locks.solve();
            auto solved=locks.offset;
            for(auto p:solved)if(!std::isfinite(locks.dot(p,p)))throw std::runtime_error("bad contact");
            final+=hits(locks).size();
            locks.offset.assign(solved.size(),{});
            initial+=hits(locks).size();
            corrected+=solved!=locks.offset;
            locks.offset=std::move(solved);
            if(locks.skin!=original)throw std::runtime_error("carrier write");
            for(int i:locks.used)locks.skin.at(i)=stage.eye;
            locks.solve();
            for(auto p:locks.offset)if(p!=RigPoint{})throw std::runtime_error("rest drift");
        }
        std::cout<<tests<<" poses, "<<locks.cloth.size()<<" nodes, "<<corrected<<" contact poses, "
                 <<initial<<" -> "<<final<<" crossings, return to rest exact\n";
        return 0;
    }
    auto rig=pmx_model::read(argv[2]);
    auto plan=pmx_model::fit(rig,target);
    ExternalStrands s;s.prepare(rig,plan);
    if(s.yawMass.empty()){std::cout<<"inactive\n";return 0;}
    int changed=0,count=0;
    size_t before=0,after=0;
    for(float yaw:{-.55f,0.f,.55f})for(float pitch:{-.35f,0.f,.55f})for(float arm:{0.f,1.2f}){
        for(int i:s.used){
            auto& name=plan.targets.at(i);
            bool head=name=="Head"||name.find("Hair")!=name.npos;
            float roll=name.starts_with("LeftArm")?arm:name.starts_with("RightArm")?-arm:0;
            s.skin[i]=around(plan.bones.at(i).bind,head?pitch:0,head?yaw:0,roll);
        }
        auto original=s.skin;
        auto mass=s.yawMass;s.yawMass.clear();s.solve();
        auto baseline=hits(s);auto offset=s.offset;
        s.yawMass=std::move(mass);s.solve();
        auto actual=hits(s);
        if(!std::includes(baseline.begin(),baseline.end(),actual.begin(),actual.end()))
            throw std::runtime_error("new crossing");
        if(original!=s.skin||(!yaw&&offset!=s.offset))throw std::runtime_error("physics regression");
        for(auto p:s.offset)if(!std::isfinite(s.dot(p,p)))throw std::runtime_error("invalid offset");
        changed+=offset!=s.offset;++count;before+=baseline.size();after+=actual.size();
    }
    std::cout<<count<<" poses, "<<changed<<" yaw corrections, "<<before<<" -> "<<after<<" crossings\n";
    return changed?0:1;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
