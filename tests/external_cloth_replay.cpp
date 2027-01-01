// Optional offline FBX replay. Arguments are rig.json, frames.bin, model.fbx.
// Or use a bind matrix dictionary in place of rig.json and --static or
// --swing in place of frames.bin to run a fixed sequence of leg raises.
// Exit 6 indicates a geometric regression. A model without a matching
// dynamic panel is explicitly reported as skipped. No game assets are written.
// For a short wrap with native Swing, append: NativeSkirt bodyKey vertices bones.
#include "cloth_shape_metrics.hpp"
#include "../src/NativeSkirtSkin.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>

namespace {
using namespace GakuActors;
namespace fs=std::filesystem;
namespace T=ClothTest;
using C=T::C;
using M=C::M;
using P=T::P;
using Json=nlohmann::json;

size_t layerHits(C& c,const T::Points& points){
    auto& layers=c.skirtLayers;
    if(layers.pairs.empty())return 0;
    layers.position=points;
    for(auto& side:layers.sides)layers.update(side);
    size_t hits=0;
    for(auto [i,j]:layers.pairs){
        const auto& a=layers.sides[i];
        const auto& b=layers.sides[j];
        if(!layers.boxesNear(a,b,0))continue;
        T::Triangle outer,inner;
        for(int k=0;k<3;++k){outer[k]=points[a.ids[k]];inner[k]=points[b.ids[k]];}
        hits+=T::intersects(outer,inner);
    }
    return hits;
}

// One count per intersecting panel triangle. Use the dominant thigh
// weights at all three corners, as in external_cloth.cpp.
size_t thighHits(const T::Points& world,const C& c,const ExternalRig& rig,const RigPlan& plan){
    std::vector<T::Triangle> body;
    for(const auto& p:rig.parts)for(size_t i=2;i<p.triangles.size();i+=3){
        T::Triangle triangle{};
        bool leg=true;
        for(int j=0;j<3;++j){
            auto k=p.triangles[i-2+j];
            auto w=p.skin.at(k);
            float total=0;
            for(int l=0;l<4;++l)if(w.weight[l]>0&&plan.targets.at(w.index[l]).ends_with("UpLeg"))total+=w.weight[l];
            if(total<=.55f||plan.panels.count(p.vertices.at(k))){leg=false;break;}
            triangle[j]=C::point(c.matrix(w),p.vertices.at(k));
        }
        if(leg)body.push_back(triangle);
    }
    if(body.empty())return 0;
    P low=body.front()[0],high=low;
    for(const auto& tri:body)for(auto p:tri)for(int k=0;k<3;++k){
        low[k]=std::min(low[k],p[k]);high[k]=std::max(high[k],p[k]);
    }
    int axis=0;
    for(int k=1;k<3;++k)if(high[k]-low[k]>high[axis]-low[axis])axis=k;
    std::array<std::vector<T::Triangle>,96> bins;
    auto bin=[&](P p){return std::clamp(int((p[axis]-low[axis])*96/std::max(.00001f,high[axis]-low[axis])),0,95);};
    for(const auto& tri:body){
        int a=bin(tri[0]),b=bin(tri[1]),d=bin(tri[2]);
        for(int t=std::min({a,b,d});t<=std::max({a,b,d});++t)bins[t].push_back(tri);
    }
    size_t hits=0;
    for(auto f:c.faces){
        T::Triangle tri{world[f[0]],world[f[1]],world[f[2]]};
        P lo{},hi{};
        for(int k=0;k<3;++k){
            lo[k]=std::min({tri[0][k],tri[1][k],tri[2][k]});
            hi[k]=std::max({tri[0][k],tri[1][k],tri[2][k]});
        }
        bool crossed=false;
        for(int t=bin(lo);!crossed&&t<=bin(hi);++t)for(const auto& b:bins[t]){
            bool disjoint=false;
            for(int k=0;k<3;++k)
                if(std::max({b[0][k],b[1][k],b[2][k]})<lo[k]||std::min({b[0][k],b[1][k],b[2][k]})>hi[k]){
                    disjoint=true;break;
                }
            if(!disjoint&&T::intersects(tri,b)){crossed=true;break;}
        }
        hits+=crossed;
    }
    return hits;
}

// Fixed-carrier stress test. Exercise both the single-pose and continuous
// paths with the same carrier, including release back to the rest pose.
struct Raise {float pitch;bool single;float side;};
constexpr std::array<Raise,16> sequence{{
    {0,false,0},{.35f,false,0},{.7f,false,0},{1,false,0},{1.25f,false,0},
    {-.7f,false,0},{-1.25f,false,0},{-.8f,true,0},{-1.2f,true,0},
    {.8f,true,0},{1.2f,true,0},{.15f,true,.4f},{-.2f,true,.55f},
    {.3f,false,.32f},{-.3f,false,.32f},{0,false,0}
}};
void raiseLegs(C& c,const RigPlan& plan,Raise pose){
    for(int k:c.used){
        const auto& name=plan.targets.at(k);
        float a=name.ends_with("UpLeg")||name=="LeftLeg"||name=="RightLeg"?pose.pitch:0;
        if(pose.single&&name.starts_with("Right"))a=0;
        M m{1,0,0,0,0,std::cos(a),std::sin(a),0,0,-std::sin(a),std::cos(a),0,0,0,0,1};
        bool left=name.starts_with("Left");
        float s=a?(left?-pose.side:pose.side):0.f;
        m=C::compose(M{std::cos(s),std::sin(s),0,0,-std::sin(s),std::cos(s),0,0,0,0,1,0,0,0,0,1},m);
        auto pivot=c.center;
        if(s){
            auto& bind=plan.bones.at(left?c.left:c.right).bind;
            pivot=C::inverseVector(bind,C::mul(C::col(bind,12),-1));
        }
        auto d=C::sub(pivot,C::point(m,pivot));
        for(int j=0;j<3;j++)m[12+j]=d[j];
        c.skin[k]=m;
    }
}

int replay(fs::path skeleton,fs::path frames,fs::path file,wchar_t** carrier){
    auto meta=Json::parse(std::ifstream(skeleton));
    const bool synthetic=frames=="--static"||frames=="--swing";
    std::vector<std::string> names;
    std::vector<M> binds;
    if(synthetic){
        if(!meta.is_object())throw std::runtime_error("Expected a bind dictionary");
        for(const auto& [key,matrix]:meta.items()){
            names.push_back(key);binds.push_back(matrix.get<M>());
        }
    }else{
        names=meta.at("names").get<std::vector<std::string>>();
        binds=meta.at("bind").get<std::vector<M>>();
    }
    if(names.empty()||names.size()!=binds.size()||names.size()>32768)throw std::runtime_error("Invalid bind table");
    TargetRig target;
    for(size_t i=0;i<names.size();++i)target[names[i]].bind=binds[i];
    auto rig=ReadExternalRig(file);
    NativeSkirtSkin native;
    if(carrier&&!native.find(carrier[0],_wtoi(carrier[2]),_wtoi(carrier[3]),target,
                            fs::path(carrier[1]).string()))throw std::runtime_error("Incompatible native skin");
    auto plan=FitExternalRig(rig,target,carrier?&native:nullptr);
    SplitNeckSurface(rig,plan);
    C cloth;
    if(carrier){
        if(!cloth.prepareNativeWrap(rig,plan))throw std::runtime_error("Expected a short native skirt");
    }else cloth.prepare(rig,plan);
    cloth.continuous=frames!="--static";
    Json out={{"profile",rig.profile},{"panels",cloth.faces.size()},{"points",cloth.cloth.size()}};
    if(carrier)out["native"]=plan.nativeSkirt;
    if(cloth.used.empty()||cloth.faces.empty()){
        out["result"]="skipped";
        std::cout<<out.dump()<<"\n";
        return 0;
    }
    std::vector<size_t> index(plan.targets.size());
    for(auto i:cloth.used){
        auto it=std::find(names.begin(),names.end(),plan.targets.at(i));
        if(it==names.end())throw std::runtime_error("Missing target "+plan.targets.at(i));
        index[i]=size_t(it-names.begin());
    }
    T::Points rest;
    for(const auto& p:cloth.cloth)rest.push_back(p.rest);
    T::Shape shape(rest,cloth.faces);
    std::vector<M> current(names.size());
    auto bytes=current.size()*sizeof(M);
    auto stride=bytes+sizeof(int32_t)+sizeof(int64_t);
    std::ifstream stream;
    size_t steps=sequence.size();
    if(!synthetic){
        stream.open(frames,std::ios::binary);
        auto fileSize=fs::file_size(frames);
        if(!stream||!fileSize||fileSize%stride)throw std::runtime_error("Missing, empty or truncated frames");
        steps=fileSize/stride;
    }
    T::Points world(rest.size()),finalPose(rest.size());
    size_t prior=0,sharp=0,created=0,flips=0,lining=0,layers=0,leg=0,failed=0;
    float stretch=1;
    for(size_t step=0;step<steps;++step){
        int32_t frame{};
        int64_t stamp{};
        if(synthetic){
            frame=int32_t(step);
            raiseLegs(cloth,plan,sequence.at(step));
        }else{
            stream.read(reinterpret_cast<char*>(&frame),sizeof(frame));
            stream.read(reinterpret_cast<char*>(&stamp),sizeof(stamp));
            if(!stream.read(reinterpret_cast<char*>(current.data()),bytes))throw std::runtime_error("Truncated pose");
            for(auto i:cloth.used){
                auto m=current[index[i]];
                for(float v:m)if(!std::isfinite(v))throw std::runtime_error("Invalid transform");
                cloth.skin[i]=C::compose(m,plan.bones.at(i).bind);
            }
        }
        cloth.solve();
        for(size_t i=0;i<rest.size();++i){
            world[i]=C::point(cloth.blend[i],C::add(rest[i],cloth.offset[i]));
            finalPose[i]=C::sub(world[i],cloth.origin);
        }
        auto row=shape.measure(cloth.posed,finalPose,cloth.scale);
        size_t reversed=0;
        for(auto [inner,outer,n]:cloth.layers){
            auto& m=cloth.blend[outer];
            auto axis=T::direction(C::sub(C::point(m,n),C::col(m,12)));
            if(C::dot(axis,C::sub(finalPose[outer],finalPose[inner]))<-.00001f*cloth.scale)++reversed;
        }
        auto hits=layerHits(cloth,finalPose);
        auto legs=thighHits(world,cloth,rig,plan);
        if(row.sharp||row.flips||row.stretch>2.5f||reversed||hits||legs){
            if(!failed)out["firstFailure"]={{"frame",frame},{"index",step},{"timestampUs",stamp}};
            ++failed;
        }
        stretch=std::max(stretch,row.stretch);
        sharp+=row.sharp;prior+=row.prior;created+=row.created;flips+=row.flips;
        lining+=reversed;layers+=hits;leg+=legs;
    }
    out.update(Json{{"result",failed?"failed":"passed"},{"frames",steps},{"failedFrames",failed},
        {"hinges",shape.hinges.size()},{"posedSharp",prior},{"sharp",sharp},{"newSharp",created},
        {"flips",flips},{"maxStretch",stretch},{"invertedLining",lining},{"layerHits",layers},{"thighHits",leg}});
    std::cout<<out.dump()<<"\n";
    return failed?6:0;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=4&&argc!=8)return 2;
    try{return replay(argv[1],argv[2],argv[3],argc==8?argv+4:nullptr);}
    catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 3;}
}
