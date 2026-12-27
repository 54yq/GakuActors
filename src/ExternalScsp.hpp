#pragma once
#include "ExternalScspPose.hpp"
#include "ScspHandContact.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace GakuActors::Scsp {
enum Channel { Shade, Rim, Line, Spec, RimGreen, EyeBase, EyeHigh, Ring, Count };

// The source forward pass with _ShadeOn=0 keeps ShadeTex and stage colour,
// excluding directional normal lighting and self-shadow from this material.
// Only infer a missing flag for the original generated preset with a matching
// authored face shade plane. An empty map explicitly records an unknown state.
template<class Json>
inline bool maskOnlyFace(const Json& card,const std::string& key,bool legacy,bool custom){
    if(custom||!key.starts_with("face/"))return false;
    auto fields=card.find("scspFaceShadeOn");
    if(fields!=card.end()){
        if(!fields->is_object())return false;
        auto flag=fields->find(key);
        return flag!=fields->end()&&flag->is_boolean()&&!flag->template get<bool>();
    }
    auto end=key.find_first_not_of("0123456789",5);
    return legacy&&card.is_object()&&end!=key.npos&&end>5&&key.compare(end,key.npos,"_face_00_col")==0;
}

// Mask-only SCSP faces have no per-vertex lighting term. Evaluate the
// performer light once in the head frame so their authored mask can move
// between the host's lit and shadow ramps without lighting the nose twice.
struct FaceLight {
    using V=std::array<float,4>;
    struct Globals { V main{},param{}; };
    static float dot(RigPoint a,RigPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
    static RigPoint cross(RigPoint a,RigPoint b){
        return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
    }
    static bool unit(RigPoint& v){
        float n=dot(v,v);
        if(!(n>1.e-10f&&std::isfinite(n)))return false;
        float s=1.f/std::sqrt(n);for(auto& x:v)x*=s;
        return true;
    }
    static V sample(const Globals& g,const RigMatrix& view,const RigPoint& eye,
                    bool ortho,const RigMatrix& head){
        V out=g.param;
        RigPoint f{head[8],head[9],head[10]},l{g.main[0],g.main[1],g.main[2]};
        if(!unit(f)||!(dot(l,l)>1.e-8f))return out;
        if(g.main[3]<=.5f){
            // Unity camera forward is -Z in view space. A perspective
            // camera uses the ray to the head, not the optical axis.
            RigPoint v{},up{view[1],view[5],view[9]};
            for(int i=0;i<3;++i)v[i]=ortho?view[4*i+2]:
                -(view[4*i]*eye[0]+view[4*i+1]*eye[1]+view[4*i+2]*eye[2]);
            if(!unit(v))return out;
            auto x=cross(v,up);
            if(!unit(x))return out;
            auto y=cross(x,v);
            for(int i=0;i<3;++i)l[i]=x[i]*g.main[0]+y[i]*g.main[1]+v[i]*g.main[2];
        }
        float nd=dot(f,l);
        if(!std::isfinite(nd))return out;
        // The shader evaluates R + (N.L - bias)/2. Full mask coverage
        // already adds the entire lit half. Preserve its front-lit value,
        // and map grazing incidence to the native terminator. Never
        // replace stage colour, shadow strength or exposure.
        out[0]+=std::clamp(.70f-nd,0.f,1.70f);
        return out;
    }
};

// The SCSP per-character buffer is unavailable in the host. Use projected
// character size to drive its two endpoints, independently of native Fresnel.
inline int rimStep(float height){
    if(!std::isfinite(height))return 15;
    float x=std::clamp((height-.72f)/.13f,0.f,1.f);
    return int(std::lround(15*x*x*(3-2*x)));
}
struct RimVertex {
    unsigned int index;
    unsigned char green,red;
    unsigned char alpha(int step,unsigned char original)const{
        int level=((15-step)*green+step*red+127)/255;
        return static_cast<unsigned char>((level<<4)|(original&15));
    }
};
struct Plane {
    int w{},h{};
    bool clampU{},clampV{};
    std::vector<unsigned char> data;
    int level(std::array<float,2> uv,int peak)const{
        auto coord=[](float u,int n,bool clamp){
            if(!std::isfinite(u))return 0.f;
            if(clamp)return std::clamp(u*n-.5f,0.f,float(n-1));
            return (u-std::floor(u))*n-.5f;
        };
        float x=coord(uv[0],w,clampU),y=coord(uv[1],h,clampV);
        int i=int(std::floor(x)),j=int(std::floor(y));
        auto row=[&](int v){
            int base=((v+h)%h)*w;
            return std::lerp(float(data[base+(i+w)%w]),float(data[base+(i+1)%w]),x-i);
        };
        return int(std::lround(std::lerp(row(j),row(j+1),y-j)*peak/255.f));
    }
};
using Binding=std::array<const Plane*,Count>;
// Body ShadeTex has half the range of the face control. Keep the full
// response at the throat, blending across the split in shared atlas space.
inline float bodyShadowRed(unsigned char mask,float strength,float neck){
    return shadowRed(127.5f,mask,strength*(.5f+.5f*std::clamp(neck,0.f,1.f)));
}
// Only the split neck can receive this layer. Keep every authored grey,
// including soft transitions. White is neutral in SCSP's ShadeTex.
struct NeckFill {
    std::vector<float> amount;
    size_t filled{},authored{};
    float red(size_t i,float strength)const{
        return std::clamp(127.5f*(1.f-strength*amount[i]),0.f,255.f);
    }
};
inline NeckFill missingNeck(const ExternalPart& part,const RigPlan& plan,
                            int width,int height,const Plane* shade){
    NeckFill out;
    if(!part.neckSurface||part.skin.size()!=part.vertices.size()||width<=0||height<=0||
       width>1024||height>1024||(shade&&(shade->w!=width||shade->h!=height||
       shade->data.size()!=size_t(width*height))))return out;
    std::vector<float> weights(part.skin.size());
    for(size_t i=0;i<weights.size();++i){
        const auto& w=part.skin[i];
        for(int j=0;j<4;++j)if(w.weight[j]>0){
            const auto& name=plan.targets.at(w.index[j]);
            if(name=="Head"||name=="Neck")weights[i]+=w.weight[j];
        }
    }
    int side=std::clamp(std::max(width,height),8,512);
    auto coverage=SkinLight::field(part,weights,side,nullptr,nullptr,true);
    if(coverage.empty())return out;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        int u=(2*x+1)*side/(2*width),v=(2*y+1)*side/(2*height);
        // Stop before the shoulders. Interpolate the bone influence in UV
        // space first so adjacent triangles agree at the collar.
        float t=std::clamp(2.f*coverage[v*side+u]-1.f,0.f,1.f);
        if(t<=0)continue;
        size_t i=y*width+x;
        if(shade&&shade->data[i]!=255){++out.authored;continue;}
        if(out.amount.empty())out.amount.resize(width*height);
        out.amount[i]=t*t*(3.f-2.f*t);
        ++out.filled;
    }
    return out;
}
struct Library {
    Library()=default;
    Library(Library&&)=default;
    Library(const Library&)=delete;
    std::vector<Plane> planes;
    std::map<std::string,Binding> bindings;
    Binding find(std::string key)const{
        for(auto& c:key)if(c>='A'&&c<='Z')c+='a'-'A';
        auto it=bindings.find(key);
        return it==bindings.end()?Binding{}:it->second;
    }
    std::vector<float> neckField(const Plane& plane,const ExternalRig& rig,const RigPlan& plan)const{
        std::vector<float> result;
        int side=std::clamp(std::max(plane.w,plane.h),8,512);
        for(const auto& part:rig.parts){
            auto stem=part.texture.stem().u8string();
            if(find(part.meshName+"/"+std::string(stem.begin(),stem.end()))[Shade]!=&plane)continue;
            std::vector<float> weights(part.skin.size());
            for(size_t i=0;i<part.skin.size();++i){
                const auto& w=part.skin[i];
                for(int j=0;j<4;++j)if(w.weight[j]>0){
                    const auto& name=plan.targets.at(w.index[j]);
                    if(name=="Head"||name=="Neck")weights[i]+=w.weight[j];
                }
            }
            auto region=SkinLight::field(part,weights,side,nullptr,nullptr,true);
            if(region.empty())continue;
            if(result.empty())result.resize(plane.data.size());
            for(int y=0;y<plane.h;++y)for(int x=0;x<plane.w;++x){
                int u=(2*x+1)*side/(2*plane.w),v=(2*y+1)*side/(2*plane.h);
                auto& value=result[y*plane.w+x];
                value=std::max(value,region[v*side+u]);
            }
        }
        return result;
    }
    // A failed read never exposes partially decoded masks.
    static Library read(std::filesystem::path file){
        // In-place upgrades retain the v1 file for a running older plugin.
        // New import directories contain a single .scsp with SCM2 magic.
        auto upgraded=decode(file.replace_extension(".scsp2"));
        if(!upgraded.bindings.empty())return upgraded;
        return decode(file.replace_extension(".scsp"));
    }
private:
    static Library decode(const std::filesystem::path& file){
        std::ifstream in(file,std::ios::binary);
        auto word=[&](){unsigned short v{};in.read(reinterpret_cast<char*>(&v),2);return int(v);};
        char magic[4]{};
        in.read(magic,4);
        int count=word();
        bool modern=std::string(magic,4)=="SCM2";
        if((!modern&&std::string(magic,4)!="SCM1")||count>512)return {};
        Library lib;
        lib.planes.resize(count);
        size_t budget=32*1024*1024;
        for(auto& p:lib.planes){
            int flags=word(),channel=(flags&3)|((flags&16)>>2);
            p.clampU=(flags&4)!=0;p.clampV=(flags&8)!=0;
            p.w=word();p.h=word();
            int keys=word();
            if(flags>(modern?31:15)||!p.w||!p.h||p.w>1024||p.h>1024||!keys||keys>128)return {};
            while(keys--){
                int length=word();
                if(!length||length>512||lib.bindings.size()>128)return {};
                std::string key(length,' ');
                in.read(key.data(),length);
                auto& dst=lib.bindings[key][channel];
                if(dst||!in)return {};
                dst=&p;
            }
            size_t bytes=p.w*p.h*(channel==Spec?3:channel==EyeBase||channel==EyeHigh?4:1);
            if(bytes>budget)return {};
            budget-=bytes;
            p.data.resize(bytes);
            if(!in.read(reinterpret_cast<char*>(p.data.data()),bytes))return {};
        }
        if(in.peek()!=EOF)return {};
        return lib;
    }
};
} // namespace GakuActors::Scsp
