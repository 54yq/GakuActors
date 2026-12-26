// BenchmarkContacts.exe frameLimit [model.fbx] captureFolder ...
// Link ExternalFbx.cpp and ExternalRig.cpp. Use 0 for the full capture.
// Without an FBX, use only captures with sequential triangle meshes.
// Timings exclude Unity API calls. Hash every solved offset outside the timed region.
#define NOMINMAX
#include "ContactPair.hpp"
#include "ExternalStrands.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstring>
#include <iostream>
using namespace GakuActors;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;

template<class Solver>
struct Measurement {
    Solver solver;
    std::vector<double> ms;
    uint64_t hash=14695981039346656037ULL;
    void sample(const std::vector<RigMatrix>& matrices,const RigPlan& plan){
        if(solver.used.empty())return;
        for(int k:solver.used)solver.skin[k]=solver.compose(matrices[k],plan.bones[k].bind);
    }
    void operator()() noexcept {
        auto start=Clock::now();
        solver.solve();
        ms.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
    }
    void checksum(){
        if(solver.used.empty())return;
        for(auto& v:solver.offset)for(auto x:v){
            uint32_t bits;std::memcpy(&bits,&x,sizeof(bits));
            hash=(hash^bits)*1099511628211ULL;
        }
    }
    void print(){
        double total=0;
        for(auto x:ms)total+=x;
        std::sort(ms.begin(),ms.end());
        std::cout<<','<<solver.cloth.size()<<','<<ms.size()<<','<<total/std::max<size_t>(1,ms.size())
                 <<','<<(ms.empty()?0:ms[(ms.size()-1)*95/100])<<','<<hash;
    }
};

// --cast captureFolder model1.fbx model2.fbx ... replays one captured
// skeleton stream on every model. This isolates scaling, not choreography.
int castBenchmark(int limit,int argc,wchar_t** argv){
    struct Actor {
        RigPlan plan;
        Measurement<ExternalStrands> hair;
        Measurement<ExternalCloth> skirt;
        std::vector<size_t> remap;
        std::vector<RigMatrix> pose;
    };
    fs::path root=argv[3];
    auto meta=nlohmann::json::parse(std::ifstream(root/"rig.json"));
    auto names=meta.at("names").get<std::vector<std::string>>();
    TargetRig target;
    for(size_t i=0;i<names.size();++i)target[names[i]].bind=meta.at("bind").at(i).get<RigMatrix>();
    std::vector<RigMatrix> input(names.size());
    for(bool batch:{false,true}){
        std::vector<Actor> cast(argc-4);
        ContactBatch jobs;
        int index=4;
        for(auto& a:cast){
            auto rig=ReadExternalRig(argv[index++]);
            a.plan=FitExternalRig(rig,target);
            SplitNeckSurface(rig,a.plan);
            for(auto& name:a.plan.targets){
                auto it=std::find(names.begin(),names.end(),name);
                if(it==names.end())return 10;
                a.remap.push_back(it-names.begin());
            }
            a.pose.resize(a.remap.size());
            a.hair.solver.prepare(rig,a.plan);
            a.skirt.solver.prepare(rig,a.plan);
            if(!a.hair.solver.used.empty())jobs.add(a.hair);
        }
        for(auto& a:cast)if(!a.skirt.solver.used.empty())jobs.add(a.skirt);
        std::ifstream poses(root/"frames.bin",std::ios::binary);
        std::vector<double> wall;
        double total=0;
        int frame;int64_t stamp;
        while((!limit||wall.size()<size_t(limit))&&poses.read(reinterpret_cast<char*>(&frame),4)){
            poses.read(reinterpret_cast<char*>(&stamp),8);
            if(!poses.read(reinterpret_cast<char*>(input.data()),input.size()*sizeof(RigMatrix)))return 8;
            for(auto& a:cast){
                for(size_t i=0;i<a.pose.size();++i)a.pose[i]=input[a.remap[i]];
                a.hair.sample(a.pose,a.plan);a.skirt.sample(a.pose,a.plan);
            }
            auto start=Clock::now();
            if(batch)jobs.solve();
            else for(auto& a:cast){
                if(!a.hair.solver.used.empty()&&!a.skirt.solver.used.empty())SolveContactPair(a.skirt,a.hair);
                else if(!a.hair.solver.used.empty())a.hair();
                else if(!a.skirt.solver.used.empty())a.skirt();
            }
            wall.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
            total+=wall.back();
            for(auto& a:cast){a.hair.checksum();a.skirt.checksum();}
        }
        if(wall.empty())return 9;
        std::sort(wall.begin(),wall.end());
        for(auto& a:cast){
            std::cout<<(batch?"batch":"pair")<<(&a-cast.data());
            a.hair.print();a.skirt.print();
            std::cout<<','<<total/wall.size()<<','<<wall[(wall.size()-1)*95/100]<<std::endl;
        }
    }
    return 0;
}

int wmain(int argc,wchar_t** argv){
    if(argc<3)return 2;
    int limit=std::stoi(argv[1]);
    std::cout<<"case,hairNodes,hairFrames,hairMs,hairP95,hairHash,skirtNodes,skirtFrames,skirtMs,skirtP95,skirtHash,wallMs,wallP95\n";
    if(argc>=5&&std::wstring(argv[2])==L"--cast")return castBenchmark(limit,argc,argv);
    bool fbx=argc>=4&&fs::path(argv[2]).extension()==".fbx";
    for(int a=fbx?3:2;a<argc;++a){
        fs::path root=argv[a];
        auto meta=nlohmann::json::parse(std::ifstream(root/"rig.json"));
        RigPlan plan;
        plan.targets=meta.at("names").get<std::vector<std::string>>();
        for(auto& b:meta.at("bind"))plan.bones.push_back({b.get<RigMatrix>(),nullptr});
        if(plan.bones.size()!=plan.targets.size()||plan.bones.empty())return 3;
        std::ifstream mesh(root/"mesh.bin",std::ios::binary);
        ExternalRig rig;
        auto names=plan.targets;
        if(fbx){
            TargetRig target;
            for(size_t i=0;i<names.size();++i)target[names[i]]=plan.bones[i];
            rig=ReadExternalRig(argv[2]);
            plan=FitExternalRig(rig,target);
            SplitNeckSurface(rig,plan);
        }else for(auto& m:meta.at("parts")){
            auto& p=rig.parts.emplace_back();
            p.meshName=m.at("name").get<std::string>();
            size_t n=m.at("count").get<size_t>();
            if(n>10000000)return 4;
            p.skin.resize(n);p.vertices.resize(n);
            for(size_t i=0;i<n;++i){
                mesh.read(reinterpret_cast<char*>(&p.vertices[i]),sizeof(RigPoint));
                mesh.read(reinterpret_cast<char*>(&p.skin[i]),sizeof(RigWeight));
                if(!mesh)return 5;
                for(int k=0;k<4;++k)if(p.skin[i].weight[k]>0&&size_t(p.skin[i].index[k])>=plan.bones.size())return 6;
                if(n%3==0)p.triangles.push_back(int(i));
            }
            if(m.at("native").get<bool>())rig.parts.pop_back();
        }
        Measurement<ExternalStrands> hair;
        Measurement<ExternalCloth> skirt;
        hair.solver.prepare(rig,plan);
        skirt.solver.prepare(rig,plan);
        std::ifstream poses(root/"frames.bin",std::ios::binary);
        std::vector<RigMatrix> matrices(plan.bones.size());
        std::vector<RigMatrix> input(names.size());
        std::vector<size_t> remap;
        for(auto& name:plan.targets){
            auto it=std::find(names.begin(),names.end(),name);
            if(it==names.end())return 10;
            remap.push_back(it-names.begin());
        }
        int frame,count=0;int64_t stamp;
        std::vector<double> wall;
        double total=0;
        while((!limit||count<limit)&&poses.read(reinterpret_cast<char*>(&frame),4)){
            poses.read(reinterpret_cast<char*>(&stamp),8);
            poses.read(reinterpret_cast<char*>(input.data()),input.size()*sizeof(RigMatrix));
            if(!poses)return 8;
            for(size_t i=0;i<remap.size();++i)matrices[i]=input[remap[i]];
            hair.sample(matrices,plan);
            skirt.sample(matrices,plan);
            auto start=Clock::now();
            if(!hair.solver.used.empty()&&!skirt.solver.used.empty())SolveContactPair(skirt,hair);
            else if(!hair.solver.used.empty())hair();
            else if(!skirt.solver.used.empty())skirt();
            wall.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
            total+=wall.back();
            hair.checksum();skirt.checksum();
            ++count;
        }
        if(!count)return 9;
        std::cout<<root.filename().string();
        hair.print();skirt.print();
        std::sort(wall.begin(),wall.end());
        std::cout<<','<<total/count<<','<<wall[(count-1)*95/100]<<std::endl;
    }
}
