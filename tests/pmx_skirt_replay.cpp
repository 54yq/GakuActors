// Read-only PMX source-skin replay, with no native skirt sample, facial morph or prop override.
// For test comparisons only. No changes to plugin settings or PMX solver.
#include "PmxSkin.hpp"
#include "ExternalStrands.hpp"
#include "cloth_shape_metrics.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <cstdint>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
namespace {
using namespace GakuActors;
using namespace GakuActors::pmx_model;
using Json=nlohmann::json;
using C=ExternalCloth;
using P=C::P;
using M=C::M;
namespace T=ClothTest;
// A hit counts an intersecting panel triangle once, not each leg triangle it
// touches. Independent from the support hull used for contact correction.
size_t intersections(const T::Points& world,const std::vector<T::Face>& faces,const std::vector<T::Triangle>& body){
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
    for(auto f:faces){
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

struct PanelSample {
    size_t part{};
    Skin::Part stream;
    std::vector<int> representatives;
    std::vector<size_t> lookup;
    std::vector<ClothTest::Face> triangles;
    ClothTest::Points rest;
};

// Probe in display space. Keep PMX's bind-space motion budget even on a
// triangle whose fitted palette is near singular. No changes at rigid rest.
void sourceFold(C& cloth,ExternalSkirtBend& bend){
    if(bend.hinges.empty()||cloth.rigidRest())return;
    auto unchanged=cloth.offset;
    for(size_t i=0;i<cloth.offset.size();++i){
        auto m=cloth.blend[i];m[12]=m[13]=m[14]=0;
        cloth.offset[i]=C::point(m,cloth.offset[i]);
    }
    auto clamp=[&](){
        bool changed=false;
        for(size_t i=0;i<cloth.offset.size();++i){
            auto& d=cloth.offset[i];
            auto v=C::inverseVector(cloth.blend[i],d);
            float r=cloth.limitCorrection(100.f,i),n=C::dot(v,v);
            if(n>r*r*1.000001f){d=C::mul(d,r/std::sqrt(n));changed=true;}
        }
        return changed;
    };
    // A small triangle at maximum travel cannot simply push its neighbour
    // farther out. Transfer part of the differential motion both ways.
    auto split=[&](){
        bool changed=false;
        for(const auto& f:cloth.faces)for(int k=0;k<3;++k){
            auto i=f[k],j=f[(k+1)%3];
            auto delta=C::sub(cloth.offset[i],cloth.offset[j]);
            auto rest=C::sub(cloth.posed[i],cloth.posed[j]),e=C::add(rest,delta);
            float limit=std::max(C::dot(rest,rest),.000025f)*4.84f;
            float d2=C::dot(e,e);
            if(d2<=limit)continue;
            auto share=C::mul(e,.52f*(1-.92f*std::sqrt(limit/d2)));
            cloth.offset[i]=C::sub(cloth.offset[i],share);
            cloth.offset[j]=C::add(cloth.offset[j],share);
            changed=true;
        }
        return changed;
    };
    auto shareOffset=[&](){
        bool changed=false;
        auto at=[&](auto i){return C::add(cloth.posed[i],cloth.offset[i]);};
        for(const auto& h:bend.hinges){
            const auto a=h.a,b=h.b,p=h.p,q=h.q;
            auto axis=C::sub(at(b),at(a));
            auto n=C::cross(axis,C::sub(at(p),at(a))),m=C::cross(C::sub(at(q),at(a)),axis);
            if(C::dot(n,m)>=h.rescue*std::sqrt(C::dot(n,n)*C::dot(m,m)))continue;
            auto prev=C::sub(cloth.posed[b],cloth.posed[a]);
            auto u=C::cross(prev,C::sub(cloth.posed[p],cloth.posed[a]));
            auto v=C::cross(C::sub(cloth.posed[q],cloth.posed[a]),prev);
            if(C::dot(u,v)<.55f*std::sqrt(C::dot(u,u)*C::dot(v,v)))continue;
            P mean{};
            for(auto i:{a,b,p,q})mean=C::add(mean,C::mul(cloth.offset[i],.25f));
            for(auto i:{a,b,p,q})
                cloth.offset[i]=C::add(cloth.offset[i],C::mul(C::sub(mean,cloth.offset[i]),.43f));
            changed=true;
        }
        return changed;
    };
    for(int pass=0;pass<20;++pass){
        bool changed=bend.restore(cloth,true);
        if(pass<14&&shareOffset())changed=true;
        if(split())changed=true;
        for(int s=0;s<12&&cloth.orient();++s)changed=true;
        if(!clamp()&&!changed){
            if(!pass){cloth.offset.swap(unchanged);return;}
            break;
        }
    }
    for(size_t i=0;i<cloth.offset.size();++i)
        cloth.offset[i]=C::inverseVector(cloth.blend[i],cloth.offset[i]);
}

struct Playback {
    // A capture contains world space transforms. The actor root itself isn't
    // recorded. Remove the common rigid hip transform, keeping relative leg
    // motion and scale, so contact tests don't depend on world travel.
    std::ifstream stream;
    std::map<std::string,size_t> index;
    std::vector<M> current;
    std::vector<size_t> order;
    float previous=1;
    size_t frames=0;

    TargetRig open(const std::filesystem::path& file,const std::filesystem::path& motion){
        auto meta=Json::parse(std::ifstream(file));
        TargetRig target;
        auto add=[&](const std::string& key,const M& bind){
            if(!index.emplace(key,index.size()).second)throw std::runtime_error("Duplicate joint name");
            for(float v:bind)if(!std::isfinite(v))throw std::runtime_error("Invalid bind matrix");
            target[key].bind=bind;
        };
        if(!meta.is_object())throw std::runtime_error("Invalid target file");
        if(motion.empty()){
            for(auto& [key,bind]:meta.items())add(key,bind.get<M>());
        }else{
            auto names=meta.at("names").get<std::vector<std::string>>();
            auto binds=meta.at("bind").get<std::vector<M>>();
            if(names.empty()||names.size()!=binds.size())throw std::runtime_error("Invalid skeleton");
            for(size_t i=0;i<names.size();++i)add(names[i],binds[i]);
            current.resize(names.size());
            stream.open(motion,std::ios::binary);
            auto size=std::filesystem::file_size(motion);
            auto bytes=sizeof(int32_t)+sizeof(int64_t)+current.size()*sizeof(M);
            if(!stream||!size||size%bytes)throw std::runtime_error("Missing or truncated capture");
            frames=size/bytes;
        }
        return target;
    }
    int32_t next(const Stage& stage,const RigPlan& plan,std::vector<M>& input){
        int32_t frame{};
        int64_t stamp{};
        stream.read(reinterpret_cast<char*>(&frame),sizeof(frame));
        stream.read(reinterpret_cast<char*>(&stamp),sizeof(stamp));
        if(!stream.read(reinterpret_cast<char*>(current.data()),current.size()*sizeof(M)))
            throw std::runtime_error("Short frame");
        if(stage.hips<0||size_t(stage.hips)>=input.size())throw std::runtime_error("Missing hip driver");
        if(order.empty()){
            for(size_t i=0;i<stage.native.size();++i)order.push_back(index.at(plan.targets.at(i)));
        }
        for(size_t i=0;i<order.size();++i){
            const M& w=current.at(order[i]);
            for(float v:w)if(!std::isfinite(v))throw std::runtime_error("Invalid transform");
            input[i]=C::compose(w,stage.native[i].bind);
        }
        previous=stage.torso<0?1:ExternalProportion::inherited(input[stage.hips],input[stage.torso],1,previous);
        for(size_t i=0;i<input.size();++i)
            input[i]=Stage::rigid(ExternalProportion::local(input[i],previous),stage.carrierPivots.at(i));
        const auto hips=input[stage.hips];
        auto inverse=Stage::relative(Stage::rotation(hips),Stage::eye);
        auto delta=C::point(inverse,C::mul(C::col(hips,12),-1));
        std::copy(delta.begin(),delta.end(),inverse.begin()+12);
        for(auto& m:input)m=C::compose(inverse,m);
        return frame;
    }
};

struct Raise {float pitch;bool single;float side;};
constexpr std::array<Raise,16> sequence{{
    {0,false,0},{.35f,false,0},{.7f,false,0},{1,false,0},{1.25f,false,0},
    {-.7f,false,0},{-1.25f,false,0},{-.8f,true,0},{-1.2f,true,0},
    {.8f,true,0},{1.2f,true,0},{.15f,true,.4f},{-.2f,true,.55f},
    {.3f,false,.32f},{-.3f,false,.32f},{0,false,0}
}};

void raiseLegs(Raise pose,const RigPlan& plan,std::vector<M>& input){
    for(size_t i=0;i<input.size();++i){
        const auto& key=plan.targets.at(i);
        bool left=key.starts_with("Left");
        if(!left&&!key.starts_with("Right"))continue;
        if(pose.single&&!left)continue;
        auto tail=key.substr(left?4:5);
        if(!tail.starts_with("UpLeg")&&!tail.starts_with("Leg")&&!tail.starts_with("Foot")&&!tail.starts_with("Toe"))continue;
        float a=pose.pitch,t=left?-pose.side:pose.side;
        M m{1,0,0,0,0,std::cos(a),std::sin(a),0,0,-std::sin(a),std::cos(a),0,0,0,0,1};
        input[i]=C::compose(M{std::cos(t),std::sin(t),0,0,-std::sin(t),std::cos(t),0,0,0,0,1,0,0,0,0,1},m);
    }
}

} // namespace

int wmain(int argc,wchar_t** argv)try{
    if(argc<4){
        std::cerr<<"usage: pmx_skirt_replay bind.json model.pmx production|labels|surface|bend [--source | --frames frames.bin]\n";
        return 2;
    }
    using namespace GakuActors;
    using namespace GakuActors::pmx_model;
    const std::filesystem::path pmx=argv[2];
    const auto mode=std::filesystem::path(argv[3]).string();
    bool sourcePoseInput=argc==5&&std::wstring(argv[4])==L"--source";
    bool capture=argc==6&&std::wstring(argv[4])==L"--frames";
    if((argc!=4&&!sourcePoseInput&&!capture)||
       (mode!="production"&&mode!="labels"&&mode!="surface"&&mode!="bend"))return 2;
    Playback playback;
    auto target=playback.open(argv[1],capture?argv[5]:L"");
    SourceTables source;DisplayRest display;
    auto rig=pmx_model::read(pmx,nullptr,&source,&display);
    if(!target.contains("Hips"))throw std::runtime_error("Missing Hips in target");
    Stage stage;
    auto plan=stage.bind(rig,target,nullptr,source,display);
    Skin skin;
    Json out={{"skinTypes",source.skinTypes},{"native",stage.native.size()},{"displayUnit",display.unit},{"scale",stage.displayScale}};
    // The optional experiment is compiled against an isolated copy of
    // ExternalRig.cpp. Never present those results as the installed path.
#ifdef GAKU_TEST_PMX_JACKET
    out["jacketExperiment"]=true;
#else
    out["jacketExperiment"]=false;
#endif
    if(!skin.prepare(source,rig,plan,stage,display.unit)){
        out["skip"]="no valid BDEF source skin";
        std::cout<<out.dump()<<"\n";return 0;
    }
    out["mode"]=mode;out["input"]=capture?"hip-relative":sourcePoseInput?"source":"native";
    // Test a classification change only. Preserve all original weights,
    // positions, grant-local pivots, carrier targets and BDEF skinning.
    auto eligible=plan;
    for(size_t i=stage.native.size();i<stage.pivots.size();++i){
        auto g=stage.grants.at(i);
        if(g.source<0||!(g.flags&0x100)||g.rate!=1||
           stage.parents.at(g.source)!=stage.parents.at(i))continue;
        auto key=plan.targets.at(g.source);
        if(key=="LeftUpLeg"||key=="RightUpLeg"||key=="LeftLeg"||key=="RightLeg"){
            eligible.targets.at(i)=key;
            out["labels"][plan.targets[i]]=key;
        }
    }
    C cloth;cloth.prepare(rig,mode=="production"?plan:eligible);cloth.continuous=true;
    ExternalStrands strands;strands.prepare(rig,plan);
    if(!cloth.skirtLayers.bend.hinges.empty()||!cloth.skirtLayers.bend.wide.empty()||!cloth.skirtLayers.pairs.empty())
        throw std::runtime_error("FBX layer constraints applied to PMX");
    out["legs"]=cloth.legs.size();out["used"]=cloth.used.size();out["faces"]=cloth.faces.size();
    out["hip"]=cloth.pmxHipWidth;
    ExternalSkirtBend bend;
    if(mode=="bend"&&!cloth.used.empty()&&!cloth.faces.empty()){
        bend.prepare(cloth);
        bend.wide.clear();
    }
    out["hinges"]=bend.hinges.size();
    out["sourceContact"]=cloth.sourceContact;
    out["panelNodes"]=cloth.cloth.size();out["layerConstraints"]=0;

    if(cloth.used.empty()||cloth.faces.empty()){
        out["skip"]=cloth.legs.empty()?"no leg samples":"no dynamic panels";std::cout<<out.dump()<<"\n";return 0;
    }

    struct Legs {
        Skin::Part stream;
        std::vector<ClothTest::Face> indices;
    };
    std::vector<Legs> thighs;
    for(size_t k=0;k<rig.parts.size();++k){
        auto& p=rig.parts[k];
        Legs s;
        for(size_t n=2;n<p.triangles.size();n+=3){
            ClothTest::Face f;
            bool ok=true;
            for(int j=0;j<3;++j){
                auto id=p.triangles.at(n-2+j);
                f[j]=id;
                auto& w=p.skin.at(id);
                float leg=0;
                for(int i=0;i<4;++i)if(w.weight[i]>0){
                    auto& key=eligible.targets.at(w.index[i]);
                    if(key=="LeftUpLeg"||key=="RightUpLeg")leg+=w.weight[i];
                }
                if(leg<=.55f||plan.panels.count(p.vertices.at(id))){ok=false;break;}
            }
            if(ok)s.indices.push_back(f);
        }
        if(!s.indices.empty()){
            s.stream=skin.partition(k,p,{});
            thighs.push_back(std::move(s));
        }
    }

    if(thighs.empty()){
        out["skip"]="no independent thigh triangles";
        std::cout<<out.dump()<<"\n";return 0;
    }
    std::vector<PanelSample> samples;
    size_t other=0,total=0;
    for(size_t k=0;k<rig.parts.size();++k){
        if(cloth.parts.at(k).links.empty()||rig.parts[k].attachment!=ExternalPart::Attachment::None)continue;
        const auto& p=rig.parts[k];
        PanelSample sample;sample.part=k;
        sample.lookup.resize(p.vertices.size(),SIZE_MAX);
        std::map<int,int> corners;
        auto& ids=skin.tab.sourceIndices.at(k);
        for(auto [j,v]:cloth.parts[k].links){
            auto [it,fresh]=corners.emplace(ids.at(j),int(corners.size()));
            sample.lookup.at(j)=it->second;
            if(fresh){sample.rest.push_back(p.vertices.at(j));sample.representatives.push_back(int(j));}
        }
        for(size_t n=2;n<p.triangles.size();n+=3){
            ClothTest::Face f;
            for(int i=0;i<3;i++)f[i]=sample.lookup.at(p.triangles[n-2+i]);
            if(std::find(f.begin(),f.end(),SIZE_MAX)!=f.end()||f[0]==f[1]||f[1]==f[2]||f[0]==f[2])continue;
            sample.triangles.push_back(f);
        }
        if(sample.triangles.empty())continue;
        if(!strands.used.empty()&&!strands.parts.at(k).links.empty()){other+=sample.triangles.size();continue;}
        sample.stream=skin.partition(k,p,{});
        total+=sample.triangles.size();
        samples.push_back(std::move(sample));
    }
    out["mixedStrandTriangles"]=other;out["checkedTriangles"]=total;
    if(!total){out["skip"]="no independent skirt stream";std::cout<<out.dump()<<"\n";return 0;}
    std::vector<ClothTest::Shape> shapes;
    for(auto& s:samples)shapes.emplace_back(s.rest,s.triangles);
    auto original=cloth.cloth;
    const size_t top=cloth.skin.size();
    struct PartSample {size_t part;Skin::Part stream;};
    std::vector<PartSample> surfaces;
    if(mode=="surface"||mode=="bend"){
        for(size_t k=0;k<rig.parts.size();++k)if(!cloth.parts.at(k).links.empty())
            surfaces.push_back({k,skin.partition(k,rig.parts[k],{})});
    }
    size_t count=capture?playback.frames:sequence.size();
    for(size_t n=0;n<count;++n){
        std::vector<M> input(stage.native.size(),Stage::eye);
        int32_t frame=int32_t(n);
        if(capture)frame=playback.next(stage,plan,input);
        else raiseLegs(sequence.at(n),plan,input);
        auto palette=stage.evaluate(input,sourcePoseInput?Stage::Input::Source:Stage::Input::Native);
        auto motion=skin.motion(stage,palette);
        for(int id:cloth.used)cloth.skin.at(id)=palette.at(id);
        // This test-only virtual palette retains the linear block used to
        // transform offsets. Match its origin to the PMX BDEF position; the
        // PMX renderer still computes its own final vertices from source data.
        if(!surfaces.empty()){
            std::vector<P> sourcePose(cloth.cloth.size());
            std::vector<bool> known(cloth.cloth.size());
            float deviation=0;
            for(auto& [k,current]:surfaces){
                std::vector<P> v(current.source.size());
                skin.draw(current,motion,palette,stage.hips,{}, {},v.data());
                for(auto [j,id]:cloth.parts.at(k).links){
                    if(known[id])deviation=std::max(deviation,ClothTest::length(C::sub(v[j],sourcePose[id])));
                    known[id]=true;sourcePose[id]=v[j];
                }
            }
            out["maxDuplicate"]=std::max(deviation,out.value("maxDuplicate",0.f));
            if(deviation>.0001f||std::find(known.begin(),known.end(),false)!=known.end())
                throw std::runtime_error("Ambiguous BDEF position at a panel node");
            cloth.skin.resize(top+cloth.cloth.size());
            for(size_t i=0;i<original.size();++i){
                auto m=cloth.matrix(original[i].w);
                auto d=C::sub(sourcePose[i],C::point(m,original[i].rest));
                for(int j=0;j<3;++j)m[12+j]+=d[j];
                cloth.skin[top+i]=m;
                cloth.cloth[i].w=RigWeight{{1},{int(top+i)}};
            }
        }
        cloth.solve();
        sourceFold(cloth,bend);
        float worst=0;
        for(size_t i=0;i<cloth.offset.size();++i){
            float ratio=ClothTest::length(cloth.offset[i])/cloth.limitCorrection(100.f,i);
            if(!std::isfinite(ratio))throw std::runtime_error("Invalid PMX correction");
            worst=std::max(worst,ratio);
        }
        if(!(worst<=1.00001f))throw std::runtime_error("PMX displacement cap exceeded");
        std::vector<T::Triangle> tris;
        for(auto& b:thighs){
            std::vector<P> ts(b.stream.source.size());
            skin.draw(b.stream,motion,palette,stage.hips,{}, {},ts.data());
            for(auto v:ts)if(!std::isfinite(ClothTest::length(v)))
                throw std::runtime_error("Non-finite thigh vertex");
            for(auto [i,j,k]:b.indices)tris.push_back({ts.at(i),ts.at(j),ts.at(k)});
        }
        size_t hits=0,penetrating=0;
        float worstPose=0;
        size_t sharp=0,start=0,created=0,flips=0,removed=0;
        float stretch=1,peak=0;
        for(size_t i=0;i<samples.size();++i){
            auto& s=samples[i];
            std::vector<P> p(s.stream.source.size()),r(p.size()),offsets(p.size());
            for(auto [j,id]:cloth.parts.at(s.part).links)offsets.at(j)=cloth.offset.at(id);
            skin.draw(s.stream,motion,palette,stage.hips,{}, {},p.data());
            skin.draw(s.stream,motion,palette,stage.hips,{},offsets,r.data());
            ClothTest::Points before,after;
            for(auto j:s.representatives){
                if(!std::isfinite(ClothTest::length(p.at(j)))||!std::isfinite(ClothTest::length(r.at(j))))
                    throw std::runtime_error("Non-finite display vertex");
                before.push_back(p[j]);after.push_back(r[j]);
                peak=std::max(peak,ClothTest::length(C::sub(p[j],r[j])));
            }
            hits+=intersections(after,s.triangles,tris);
            penetrating+=intersections(before,s.triangles,tris);
            for(auto [j,id]:cloth.parts.at(s.part).links){
                auto v=C::point(cloth.matrix(original.at(id).w),cloth.cloth.at(id).rest);
                worstPose=std::max(worstPose,ClothTest::length(C::sub(v,p[j])));
            }
            auto row=shapes[i].measure(before,after);
            flips+=row.flips;start+=row.prior;sharp+=row.sharp;created+=row.created;removed+=row.removed;
            stretch=std::max(stretch,row.stretch);
        }
        out["frames"].push_back({{"frame",frame},{"hits",hits},{"initialHits",penetrating},{"body",tris.size()},{"deviation",worstPose},{"cap",worst},{"skinSharp",start},{"sharp",sharp},{"created",created},
            {"removed",removed},{"flips",flips},{"stretch",stretch},{"peakMm",peak*1000}});
    }
    std::cout<<out.dump()<<"\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 3;}
