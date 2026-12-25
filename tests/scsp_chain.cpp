// Replay NativeRigCapture matrices against fitted SCSP meshes. No game writes.
#include "ExternalScspPose.hpp"
#include <nlohmann/json.hpp>
#include <iostream>
using namespace GakuActors;
using P=Scsp::Pivots;
using J=nlohmann::json;
static RigPoint add(RigPoint a,RigPoint b,float s=1){
    for(int j=0;j<3;++j)a[j]+=s*b[j];
    return a;
}
static float distance(RigPoint a,RigPoint b={}){
    auto d=add(a,b,-1);return std::sqrt(SkinLight::dot(d,d));
}
static RigPoint point(const RigMatrix& m,RigPoint p){
    return add(P::vector(m,p),{m[12],m[13],m[14]});
}
int wmain(int argc,wchar_t** argv){
    if(argc<3)return 2;
    const P::Rotation identity{0,0,0,1},swing{0,.6f,0,.8f};
    auto half=P::proximal(identity,{-.8660254f,0,0,-.5f});
    if(std::abs(half[0]-.5f)>1e-5f||std::abs(half[3]-.8660254f)>1e-5f||
       P::proximal(identity,swing)!=identity)return 13;
    for(std::string side:{"Left","Right"}){
        if(P::owner(side+"Eye")!=P::Head)return 14;
        for(auto digit:{"Thumb","Index","Middle","Ring","Pinky"})for(int i=1;i<=3;++i)
            if(P::owner(side+"Hand"+digit+std::to_string(i))!=(side=="Left"?P::LA:P::RA))return 15;
        for(auto leg:{"UpLeg","UpLeg_Roll_H","Leg","Leg_H","Foot","ToeBase"})
            if(P::owner(side+leg)!=P::Chest)return 16;
    }
    std::filesystem::path dir(argv[1]);
    auto meta=J::parse(std::ifstream(dir/"rig.json"));
    TargetRig target;
    std::map<std::string,size_t> index;
    for(size_t i=0;i<meta.at("names").size();++i){
        auto key=meta["names"][i].get<std::string>();
        target[key].bind=meta.at("bind").at(i).get<RigMatrix>();
        index[key]=i;
    }
    std::ifstream in(dir/"frames.bin",std::ios::binary);
    std::vector<std::vector<RigMatrix>> frames;
    char header[12];
    while(in.read(header,sizeof header)){
        auto& row=frames.emplace_back(index.size());
        if(!in.read(reinterpret_cast<char*>(row.data()),row.size()*sizeof(RigMatrix)))return 3;
    }
    if(frames.empty()||in.gcount()||!in.eof())return 4;
    std::cout<<"frames="<<frames.size()<<"\n";
    bool pass=true;
    for(int arg=2;arg<argc;++arg){
        std::filesystem::path file(argv[arg]);
        auto path=J::parse(std::ifstream(file)).at("source").get<std::string>();
        auto rig=ReadExternalRig(std::filesystem::u8path(path));
        auto plan=FitExternalRig(rig,target);
        P pivots;
        if(!pivots.prepare(rig,target))return 5;
        std::vector<int> groups;
        for(auto& key:plan.targets){
            int group=P::Chest;
            for(std::string side:{"Left","Right"}){
                if(key.starts_with(side+"Arm")||key.starts_with(side+"ForeArm")||key.starts_with(side+"Hand"))
                    group=side=="Left"?P::LA:P::RA;
                if(key==side+"Eye")group=P::Head;
            }
            groups.push_back(group);
            if(group&&P::owner(key)!=group)pass=false;
            if(!group&&key.find("Hair")==key.npos&&key!="Head_Face"&&
               std::find(P::names,P::names+P::N,key)==P::names+P::N&&P::owner(key)!=P::Chest)return 6;
        }
        struct Edge { RigPoint a,b;RigWeight wa,wb; };
        std::vector<Edge> edges;
        size_t vertices=0;
        for(auto& part:rig.parts){
            if(part.skin.size()!=part.vertices.size())return 17;
            for(auto& w:part.skin){
                float sum=0;
                for(int k=0;k<4;k++)if(w.weight[k]){
                    if(w.weight[k]<0||!std::isfinite(w.weight[k])||size_t(w.index[k])>=groups.size())return 7;
                    sum+=w.weight[k];
                }
                if(std::abs(sum-1)>.001f)return 8;
                ++vertices;
            }
            for(size_t i=0;i<part.triangles.size();++i){
                auto a=part.triangles[i],b=part.triangles[i%3==2?i-2:i+1];
                auto wa=part.skin.at(a),wb=part.skin.at(b);
                int side=groups.at(wa.index[0]);
                if(side!=P::LA&&side!=P::RA)continue;
                bool upper=false,lower=false,mixed=false;
                for(auto w:{wa,wb})for(int k=0;k<4;k++)if(w.weight[k]>0){
                    int id=w.index[k];
                    mixed|=groups.at(id)!=side;
                    auto& key=plan.targets.at(id);
                    if(key.find("ForeArm")!=key.npos)lower=true;
                    else if(key.find("Arm")!=key.npos)upper=true;
                }
                if(upper&&lower&&!mixed&&distance(part.vertices[a],part.vertices[b])>.001f)
                    edges.push_back({part.vertices[a],part.vertices[b],wa,wb});
            }
        }
        if(edges.empty())return 9;
        float worst=0,peak=0;
        size_t changed=0;
        for(auto& row:frames){
            P::Frame frame;
            for(int j=0;j<P::N;++j)frame[j]=row.at(index.at(P::names[j]));
            auto delta=pivots.solve(frame);
            for(auto& offset:delta)if(!std::isfinite(distance(offset)))return 18;
            auto held=pivots.solve(frame,{100,0}),shared=pivots.solve(frame,{50,50});
            if(held[P::LS]!=RigPoint{}||held[P::LA]!=RigPoint{}||held[P::RA]!=delta[P::RA]||
               held[P::Head]!=delta[P::Head]||held[P::Neck]!=delta[P::Neck])return 11;
            for(int j=P::LS;j<P::N;++j)
                if(distance(add(shared[j],shared[j]),delta[j])>.000001f)return 12;
            peak=std::max({peak,distance(delta[P::LA]),distance(delta[P::RA])});
            auto vertex=[&](RigPoint p,RigWeight w){
                RigPoint native{},shift{};
                for(int k=0;k<4;k++)if(w.weight[k]>0){
                    int id=w.index[k];auto& key=plan.targets[id];
                    auto q=point(row.at(index.at(key)),point(plan.bones[id].bind,p));
                    native=add(native,q,w.weight[k]);
                    shift=add(shift,delta[P::owner(key)],w.weight[k]);
                }
                return std::pair{native,add(native,shift)};
            };
            for(auto& e:edges){
                auto [a,c]=vertex(e.a,e.wa);auto [b,d]=vertex(e.b,e.wb);
                float diff=std::abs(distance(a,b)-distance(c,d));
                if(!std::isfinite(diff))return 10;
                worst=std::max(worst,diff);
                if(diff>.001f)++changed;
            }
        }
        std::cout<<file.stem().string()<<" vertices="<<vertices<<" elbowEdges="<<edges.size()
                 <<" peakOffsetMm="<<peak*1000<<" maxEdgeChangeMm="<<worst*1000
                 <<" over1mm="<<changed<<std::endl;
        pass&=worst<.00001f;
    }
    return pass?0:1;
}
