#include "ExternalScsp.hpp"
#include "ExternalLiveSurface.hpp"
#include <nlohmann/json.hpp>
#include <iostream>
using namespace GakuActors;
using J=nlohmann::json;
using P=Scsp::Pivots;
static J read(const wchar_t* file){return J::parse(std::ifstream(std::filesystem::path(file)));}
static RigPoint add(RigPoint a,RigPoint b,float sign=1){
    for(int i=0;i<3;++i)a[i]+=sign*b[i];return a;
}
static float length(RigPoint p){return std::sqrt(SkinLight::dot(p,p));}
static RigMatrix world(const J& bone){
    auto [x,y,z,w]=bone[1].get<std::array<float,4>>();
    auto [px,py,pz]=bone[0].get<RigPoint>();
    return {1-2*(y*y+z*z),2*(x*y+z*w),2*(x*z-y*w),0,
            2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w),0,
            2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y),0,px,py,pz,1};
}
int wmain(int argc,wchar_t** argv){
    if(argc<4)return 2;
    TargetRig t;
    auto target=read(argv[1]),pose=read(argv[2]).at("hp");
    for(auto& [k,m]:target.items())t[k].bind=m.get<RigMatrix>();
    P::Frame frame{};
    for(int i=0;i<P::N;i++)frame[i]=world(pose.at(P::names[i]));
    if(Scsp::shadowRed(128,0,1)!=0||Scsp::shadowRed(128,255,1)!=128||
       Scsp::shadowRed(128,0,0)!=128||Scsp::shadowRed(128,128,1)<64)return 3;
    for(int r=0;r<256;++r){
        auto mask=static_cast<unsigned char>(r);
        float body=Scsp::bodyShadowRed(mask,1,0),neck=Scsp::bodyShadowRed(mask,1,1);
        if(std::abs(body-(127.5f-.25f*(255-r)))>.001f||
           neck!=Scsp::shadowRed(127.5f,mask,1)||
           std::abs(Scsp::bodyShadowRed(mask,1,.5f)-(body+neck)*.5f)>.001f||
           Scsp::bodyShadowRed(mask,0,1)!=127.5f)return 12;
    }
    {
        Scsp::Library lib;
        Scsp::Plane plane{16,16,false,false,std::vector<unsigned char>(256)};
        lib.bindings["skin/atlas"][Scsp::Shade]=&plane;
        ExternalRig sample;
        RigPlan plan;plan.targets={"LeftHand","Neck"};
        for(int j=0;j<2;++j){
            auto& part=sample.parts.emplace_back();
            part.meshName="skin";part.texture="atlas.png";part.neckSurface=j!=0;
            part.vertices.resize(3);part.triangles={0,1,2};
            float x=.5f*j;
            part.uv={{x,0},{x+.5f,0},{x,1}};
            part.skin.resize(3);
            for(auto& w:part.skin){w.index[0]=j;w.weight[0]=1;}
        }
        auto field=lib.neckField(plane,sample,plan);
        if(field.size()!=256||field[34]!=0||field[42]!=1)return 13;
        std::reverse(sample.parts.begin(),sample.parts.end());
        if(lib.neckField(plane,sample,plan)!=field)return 14;
    }
    Scsp::RimVertex rim{0,0,static_cast<unsigned char>(17*Scsp::faceRim(1,24,false))};
    if(rim.alpha(6,8)!=24||Scsp::faceRim(1,24,true)!=1||Scsp::faceRim(0,0,false)!=0)return 10;
    for(int arg=3;arg<argc;++arg){
        auto file=std::filesystem::u8path(read(argv[arg]).at("source").get<std::string>());
        auto rig=ReadExternalRig(file);
        auto plan=FitExternalRig(rig,t);
        P pivots;
        if(!pivots.prepare(rig,t))return 4;
        auto before=rig.parts;
        bool sourceVowels=false;
        RefineLiveFace(rig,&sourceVowels);
        if(!sourceVowels)return 11;
        size_t verified=0;
        for(size_t i=0;i<before.size();i++){
            auto& src=before[i];auto& part=rig.parts[i];
            if(src.vertices!=part.vertices||src.normals!=part.normals)return 5;
            for(int j=1;j<=33;++j){
                auto& spec=native_lips::lips[j];
                if(spec.gap<=0)continue;
                for(auto& m:part.morphs)if(m.name==NumberedRole("mouth",j)){
                    for(auto& original:src.morphs)if(FaceKey(original.name)==spec.basis){
                        if(original.delta!=m.delta)return 6;
                        ++verified;
                    }
                }
            }
        }
        if(!verified)return 7;
        SplitNeckSurface(rig,plan);
        auto offsets=pivots.solve(frame);
        P::Offsets expected{},source{},rest{};
        for(int i=0;i<P::N;i++){
            auto name=P::names[i];
            if(!SkinLight::pivot(t,name,rest[i]))return 8;
            if(!i)continue;
            auto index=std::find(rig.bones.begin(),rig.bones.end(),name)-rig.bones.begin();
            source[i]=rig.origins.at(index);source[i][0]*=rig.x;source[i][2]*=rig.z;
        }
        auto shift=add(rest[P::LA],source[P::LA],-1);shift[0]=0;
        source[P::Chest]=rest[P::Chest];
        auto rotate=[&](int i,RigPoint p){return P::vector(frame[i],P::vector(pivots.bind[i],p));};
        for(int j=1;j<P::N;j++){
            source[j]=add(source[j],shift);
            auto p=P::parent[j];
            expected[j]=add(expected[p],rotate(p,add(source[j],source[p],-1)));
        }
        float worst=0,prior=0;
        size_t points=0;
        for(auto& part:rig.parts)if(part.neckSurface||part.meshName=="face"){
            for(size_t i=0;i<part.vertices.size();i++){
                auto& w=part.skin[i];
                RigPoint current{},ref{},old{};
                for(int h=0;h<4;h++)if(w.weight[h]>0){
                    auto key=plan.targets.at(w.index[h]);
                    auto it=std::find(P::names,P::names+P::N,key);
                    if(it==P::names+P::N)continue;
                    int j=int(it-P::names);auto p=part.vertices[i];
                    auto q=add(expected[j],rotate(j,add(p,source[j],-1)));
                    auto native=add(RigPoint{frame[j][12],frame[j][13],frame[j][14]},rotate(j,add(p,rest[j],-1)));
                    native=add(native,{frame[0][12],frame[0][13],frame[0][14]},-1);
                    old=add(old,native,w.weight[h]);
                    current=add(current,add(native,offsets[j]),w.weight[h]);
                    ref=add(ref,q,w.weight[h]);
                }
                worst=std::max(worst,length(add(current,ref,-1)));
                prior=std::max(prior,length(add(old,ref,-1)));
                ++points;
            }
        }
        std::cout<<arg-3<<" vertices="<<points<<" vowels="<<verified<<" oldMm="<<prior*1000
                 <<" newMm="<<worst*1000<<" headDelta="<<length(offsets[P::Head])*1000<<std::endl;
        if(!points||worst>.0001f)return 9;
    }
}
