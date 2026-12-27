#pragma once
#include "ExternalFbx.hpp"
#include "ExternalPmx.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace GakuActors::Outline {
using Color=std::array<unsigned char,4>;
using RGB=std::array<float,3>;
namespace fs=std::filesystem;
struct Material {
    float width{};
    std::array<float,4> color{};
    bool line{};
};
using Library=std::map<std::string,Material>;
enum class Coverage { Opaque, Clip, Blend };
struct Surface {
    Coverage mode;
    float cutoff,alpha;
    int cull,zwrite,queue;
    bool outline=true;
};
using Surfaces=std::map<std::string,Surface>;

inline Surfaces readSurfaces(const nlohmann::json& doc){
    Surfaces result;
    auto surfaces=doc.find("surfaces");
    if(surfaces==doc.end()||!surfaces->is_object()||surfaces->size()>128)return {};
    for(const auto& [key,item]:surfaces->items()){
        auto slash=key.find('/');
        if(!slash||slash==std::string::npos||key.size()>512||!item.is_object())continue;
        auto texture=std::string_view(key).substr(slash+1);
        if(!texture.starts_with("dress_")&&!texture.starts_with("acce_"))continue;
        auto number=[&](const char* name,int low,int high,bool integer){
            auto x=item.find(name);
            return x!=item.end()&&(integer?x->is_number_integer():x->is_number())&&
                x->get<double>()>=low&&x->get<double>()<=high;
        };
        if(!number("alpha",0,1,false)||!number("cutoff",0,1,false)||
           !number("cull",0,2,true)||!number("zwrite",0,1,true)||!number("queue",-1,5000,true))continue;
        auto mode=item.find("mode");
        if(mode==item.end()||(*mode!="clip"&&*mode!="blend"&&*mode!="opaque"))continue;
        if(item.contains("outline")&&!item.at("outline").is_boolean())continue;
        result.emplace(key,Surface{*mode=="clip"?Coverage::Clip:*mode=="blend"?Coverage::Blend:Coverage::Opaque,
            item.at("cutoff").get<float>(),item.at("alpha").get<float>(),item.at("cull").get<int>(),
            item.at("zwrite").get<int>(),item.at("queue").get<int>(),item.value("outline",true)});
    }
    return result;
}

// Keep coverage per renderer. Both an opaque pin and a clipped decal can
// occupy different UV islands of the very same PNG.
struct Routing {
    const Surface* source;
    bool blend,clip,probe;
    bool cutout(bool mask)const{return clip||(probe&&mask);}
    bool opaqueFabric()const{return !clip&&!probe&&!blend;}
    bool noInk(const Material* ink)const{
        return source&&(!source->outline||(ink&&(!ink->width||!ink->color[3])));
    }
    bool blendInk(const Material* ink)const{
        return source&&blend&&ink&&!noInk(ink);
    }
    bool muteShell(bool cut,const Material* ink,bool lineMap,bool active)const{
        return noInk(ink)||(cut&&((!ink&&!lineMap)||!active));
    }
};
inline Routing route(const Surface* source,bool legacyBlend,bool legacyClip){
    if(source)return {source,source->mode==Coverage::Blend,source->mode==Coverage::Clip,false};
    return {nullptr,legacyBlend,false,!legacyBlend&&legacyClip};
}

// Sidecars are optional and contain values only. Never follow asset paths in JSON.
inline Library read(fs::path file,Surfaces* surfaces=nullptr){
    using Json=nlohmann::json;
    if(surfaces)surfaces->clear();
    try{
        file.replace_extension(".outline.json");
        std::error_code ec;
        if(!fs::is_regular_file(file,ec)||fs::is_symlink(file,ec)||ec)return {};
        const auto size=fs::file_size(file,ec);
        if(ec||!size||size>256*1024)return {};
        std::string data(size,0);
        if(!std::ifstream(file,std::ios::binary).read(data.data(),size))return {};
        std::vector<std::set<std::string>> seen;
        auto doc=Json::parse(data,[&](int depth,Json::parse_event_t event,Json& node){
            using Event=Json::parse_event_t;
            if(depth>5)throw std::runtime_error("Outline metadata too deep");
            if(event==Event::object_start)seen.emplace_back();
            if(event==Event::object_end)seen.pop_back();
            if(event==Event::key&&!seen.back().insert(node.get<std::string>()).second)
                throw std::runtime_error("Ambiguous outline metadata");
            return true;
        });
        if(doc.at("version")!=1)return {};
        const auto& materials=doc.at("materials");
        if(!materials.is_object()||materials.size()>512)return {};
        Library lib;
        for(const auto& [key,item]:materials.items()){
            if(key.empty()||key.size()>512||!item.is_object()||
               !item.contains("color")||!item.contains("width")||!item.contains("line"))continue;
            const auto& c=item.at("color");
            if(!c.is_array()||c.size()!=4||!item.at("width").is_number()||!item.at("line").is_boolean()||
               !std::all_of(c.begin(),c.end(),[](const Json& x){
                   return x.is_number()&&x.get<double>()>=0&&x.get<double>()<=16;
               }))continue;
            auto w=item.at("width").get<double>();
            if(w<0||w>16)continue;
            lib.emplace(key,Material{float(w),c.get<std::array<float,4>>(),item.at("line").get<bool>()});
        }
        if(surfaces)*surfaces=readSurfaces(doc);
        return lib;
    }catch(const std::exception&){return {};}
}

// The regular diffuse texture is the last resort for unlabelled fabric/hair.
// A bounded, per-import palette avoids GPU readbacks and full-size CPU copies.
struct TintMap {
    static constexpr int size=64;
    std::vector<Color> pixels;
    void load(const fs::path& file){
        std::error_code ec;
        if(file.empty()||fs::file_size(file,ec)>32*1024*1024||ec)return;
        const auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        if(FAILED(hr)&&hr!=RPC_E_CHANGED_MODE)return;
        struct Apartment {bool owned;~Apartment(){if(owned)CoUninitialize();}} com{SUCCEEDED(hr)};
        using Microsoft::WRL::ComPtr;
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICBitmapScaler> scaled;
        ComPtr<IWICFormatConverter> out;
        UINT w{},h{};
        if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))||
           FAILED(factory->CreateDecoderFromFilename(file.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder))||
           FAILED(decoder->GetFrame(0,&frame))||FAILED(frame->GetSize(&w,&h))||!w||!h||w>4096||h>4096||
           FAILED(factory->CreateBitmapScaler(&scaled))||
           FAILED(scaled->Initialize(frame.Get(),size,size,WICBitmapInterpolationModeFant))||
           FAILED(factory->CreateFormatConverter(&out))||
           FAILED(out->Initialize(scaled.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,
                                  nullptr,0,WICBitmapPaletteTypeCustom)))return;
        pixels.resize(size*size);
        if(FAILED(out->CopyPixels(nullptr,size*4,size*size*4,reinterpret_cast<BYTE*>(pixels.data()))))pixels.clear();
    }
    bool sample(std::array<float,2> uv,RGB& tint)const{
        if(pixels.empty()||!std::isfinite(uv[0])||!std::isfinite(uv[1]))return false;
        auto coord=[](float x){return std::min(size-1,int((x-std::floor(x))*size));};
        auto c=pixels[(size-1-coord(uv[1]))*size+coord(uv[0])];
        if(c[3]<32)return false;
        // A dark local tint in the native 0..5 range, never the lit surface.
        for(int j=0;j<3;++j)tint[j]=c[j]*c[j]*(4.f/(255*255*15));
        return true;
    }
};
struct Cache {
    std::map<fs::path,Library> libraries;
    std::map<fs::path,Surfaces> surfaces;
    std::map<fs::path,TintMap> tints;
    void add(const fs::path& path){
        auto folder=path.parent_path();
        if(!libraries.contains(folder))libraries.emplace(folder,read(path,&surfaces[folder]));
    }
    const Surface* surface(const ExternalPart& p,const std::string& key)const{
        auto it=surfaces.find(p.texture.parent_path());
        if(it==surfaces.end())return nullptr;
        auto entry=it->second.find(key);
        return entry==it->second.end()?nullptr:&entry->second;
    }
    const Material* find(const ExternalPart& p,const std::string& key)const{
        auto it=libraries.find(p.texture.parent_path());
        if(it==libraries.end())return nullptr;
        auto entry=it->second.find(key);
        return entry==it->second.end()?nullptr:&entry->second;
    }
    const TintMap* tint(const fs::path& path){
        if(path.empty())return nullptr;
        auto [it,inserted]=tints.try_emplace(path);
        if(inserted)it->second.load(path);
        return it->second.pixels.empty()?nullptr:&it->second;
    }
};

inline void writeInk(Color& v,RGB rgb){
    auto q=[](float x){return int(std::clamp(x,0.f,1.f)*15+.5f);};
    v[0]=static_cast<unsigned char>(16*q(rgb[0])+q(rgb[1]));
    v[1]=static_cast<unsigned char>(16*q(rgb[2])+(v[1]&15)); // preserve RampAdd
}

// Measure the neighbourhood in fitted metres, before animated deformation.
// Coincident triangle corners share a radius; never weld or move the actual mesh.
struct Neighbourhood {
    float length{};
    RigPoint outward{};
    unsigned count{};
    void add(const RigPoint& p,const RigPoint& q){
        float d=0;
        for(int i=0;i<3;++i)d+=(p[i]-q[i])*(p[i]-q[i]);
        if(!(d>1.e-14f))return;
        d=std::sqrt(d);length+=d;++count;
        for(int i=0;i<3;++i)outward[i]+=(p[i]-q[i])/d;
    }
    float bend(const RigPoint& n)const{
        return count?(n[0]*outward[0]+n[1]*outward[1]+n[2]*outward[2])/count:0;
    }
};
// Midpoints of the native mean-edge-length bins in millimetres. Positive
// widths in the four reference meshes cluster near 2/4/8/11 for primary
// hair, and 9/9/11/15 for non-skin body surfaces. Interpolate across bins.
inline float nativeWidth(bool hair,float mm){
    constexpr float radius[]{1,3.5f,7.5f,15};
    constexpr float strand[]{2,4,8,11},cloth[]{9,9,11,15};
    const auto* values=hair?strand:cloth;
    for(int i=1;i<4;++i)if(mm<radius[i])
        return std::lerp(values[i-1],values[i],std::max(0.f,(mm-radius[i-1])/(radius[i]-radius[i-1])));
    return values[3];
}
struct Options {
    const std::vector<unsigned char>* protect{};
    bool hair{},fabric{},fixedWidth{},mask{};
    bool authoredFabric{};
    const Material* source{};
    const pmx_model::OutlinePart* pmx{};
    const TintMap* tint{};
    float reference=.0006f;
};
struct Stats {
    size_t ink{},width{},depth{};
    const char* origin="legacy";
    // The inverted hull is a separate draw. At zero width a reversed
    // fabric triangle can paint solid ink on top of the base triangle.
    // An unfitted material can also start at zero width. Mirrored sheets
    // still overlap their original triangles even if no width was edited.
    bool removedShell(size_t active,size_t reversed=0)const{
        return active==0&&(width!=0||reversed!=0);
    }
};
// Campus/Actor/Default LightMode tags (not the human-readable pass names).
inline constexpr const char* shellPasses[]{
    "UniversalForwardOutline","UniversalGBufferOutline","DepthOnlyPass2","OutlineMotionVectors"
};
inline Stats fit(const ExternalPart& p,const Options& opt,std::vector<Color>& colors){
    Stats out;
    if(colors.size()!=p.vertices.size()||p.normals.size()!=colors.size())return out;
    auto edge=opt.pmx;
    if(edge&&(!edge->valid||edge->scale.size()!=colors.size()))edge=nullptr;
    const auto* src=opt.source;
    const bool silhouette=opt.hair||opt.fabric;
    // A source clothing constant, like a Line plane, already specifies
    // the width. Tessellation and curvature must not amplify that ink.
    const bool authored=opt.authoredFabric&&src&&!edge&&opt.fabric;
    const bool estimate=silhouette&&!opt.mask&&!edge&&!opt.fixedWidth&&!authored;
    const bool depth=silhouette&&!opt.fixedWidth&&!authored;
    if(!edge&&!src&&!silhouette)return out;
    out.origin=edge?"pmx":src?"material":opt.mask?"mask":"native";
    std::map<RigPoint,Neighbourhood> field;
    if(estimate||depth){
        for(size_t t=0;t+2<p.triangles.size();t+=3)for(int k=0;k<3;++k){
            const auto& x=p.vertices.at(p.triangles[t+k]);
            auto& f=field[x];
            f.add(x,p.vertices.at(p.triangles[t+(k+1)%3]));
            f.add(x,p.vertices.at(p.triangles[t+(k+2)%3]));
        }
    }
    RGB ink{};
    if(edge||src){
        const auto& c=edge?edge->color:src->color;
        // Preserve relative hues. SCSP/Unity colour constants can be
        // brighter than the native palette. PMX explicitly authors light ink.
        float gain=edge?1.f:1.f/std::max(1.f,3.f*std::max({c[0],c[1],c[2]}));
        for(int i=0;i<3;++i)ink[i]=c[i]*gain;
    }
    for(size_t i=0;i<colors.size();++i){
        auto& v=colors[i];
        const int old=v[2]&15;
        if(!old||(opt.protect&&opt.protect->at(i)))continue;
        float width=float(old);
        bool bias=false;
        if(edge){
            if(!edge->enabled||edge->color[3]<=0||edge->width<=0||edge->scale[i]<=0)width=0;
            else if(!opt.fixedWidth){
                // PMX size and per-vertex multiplier are in relative units.
                width*=std::min(1.f,edge->color[3])*edge->scale[i]*edge->width;
            }
        }else if(src&&(src->width==0||src->color[3]<=0)){
            width=0;
        }else if(authored&&!opt.mask&&!opt.fixedWidth){
            width*=std::min(1.f,src->width/opt.reference);
        }
        if(width>0&&depth){
            auto it=field.find(p.vertices[i]);
            if(it!=field.end()&&it->second.count){
                const auto& f=it->second;
                const float mm=1000*f.length/f.count;
                const float bend=f.bend(p.normals[i]);
                if(estimate){
                    float goal=nativeWidth(opt.hair,mm);
                    // A constant source width sets the overall scale, not a
                    // second multiplier on an already converted Line plane.
                    if(src&&!src->line)goal*=std::clamp(src->width/opt.reference,0.f,2.f);
                    if(bend<-.15f)goal*=.8f;
                    width=goal;
                }
                // Only a shallow local bias in broad, recessed regions.
                // Native assets also contain entirely unbiased meshes.
                bias=bend<-.07f&&mm>=(opt.hair?7.5f:15.f);
            }
        }
        const int level=int(std::clamp(width,0.f,15.f)+.5f);
        if(level!=old)++out.width;
        v[2]=static_cast<unsigned char>((v[2]&240)|level);
        if(!level)continue;
        if(bias&&!(v[2]&240)){v[2]|=16;++out.depth;}
        if(edge||src){writeInk(v,ink);++out.ink;}
        else if(opt.tint&&p.uv.size()==colors.size()&&opt.tint->sample(p.uv[i],ink)){
            writeInk(v,ink);++out.ink;
        }
    }
    return out;
}
}
