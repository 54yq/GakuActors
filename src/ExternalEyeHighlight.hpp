#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>

namespace GakuActors::EyeHighlight {
enum class Layer { None, Iris, Highlight };

// All five SEKAI face sections can be named Face. Use the FBX material,
// including the optional numeric variant and Blender's duplicate suffix.
inline bool matches(std::string_view name,std::string_view key){
    if(name.size()<key.size())return false;
    for(size_t i=0;i<key.size();++i){
        char c=name[i];
        if(c>='A'&&c<='Z')c=char(c-'A'+'a');
        if(c!=key[i])return false;
    }
    auto rest=name.substr(key.size());
    for(char sep:{'_','.'})if(rest.starts_with(sep)){
        rest.remove_prefix(1);
        auto n=rest.find_first_not_of("0123456789");
        if(n==0||rest.empty())return false;
        rest=rest.substr(n==rest.npos?rest.size():n);
    }
    return rest.empty();
}
inline bool faceLine(std::string_view name){
    return matches(name,"mtl_chr_eyebrow")||matches(name,"mtl_chr_eyelash");
}
inline Layer classify(std::string_view profile,std::string_view name){
    if(profile!="SEKAI")return Layer::None;
    if(matches(name,"mtl_chr_ehl"))return Layer::Highlight;
    if(matches(name,"mtl_chr_eye"))return Layer::Iris;
    return Layer::None;
}

struct Route {
    const char* material{};
    int queue{};
    bool clip{};
};
inline Route route(Layer layer,bool eye,bool highlight,bool cutout){
    if(layer==Layer::Iris)return {eye?"m_eye":nullptr,2002};
    if(layer==Layer::Highlight){
        if(highlight)return {"m_ehl",2204};
        if(eye)return {"m_eye",2204};
        if(cutout)return {"m_hirco",2204,true};
        // An opaque face fallback would hide the entire iris.
    }
    return {};
}

// Campus' eye-reflection variants sample the actor shadow even when the
// renderer opts out. Use the lit end of the native ramp for the diffuse
// eye sheet only. RGB is a multiplier and alpha controls shadow tint.
inline constexpr std::array<unsigned char,4> litRamp{255,255,255,0};
inline bool useLitRamp(std::string_view material,bool eyeSheet,Layer layer,bool receive){
    return eyeSheet&&!receive&&layer!=Layer::Highlight&&
           (material=="m_eye"||material=="m_ebs");
}

inline bool followFace(std::string_view profile,std::string_view material,bool eyeSheet,Layer layer,bool receive){
    return profile=="SCSP"&&useLitRamp(material,eyeSheet,layer,receive);
}

// Same strict mask test as the downloader. Color32 (RGBA) and GDI+ (BGRA)
// have identical gray values and alpha offsets. Never reinterpret a tint
// or authored transparency, including the new white RGB / coverage PNG.
inline bool intensityMask(const unsigned char* data,size_t count){
    if(!data||!count||count>4096u*4096u)return false;
    size_t black=0;
    for(size_t i=0;i<count;++i){
        const auto* p=data+4*i;
        if(p[3]!=255||p[0]!=p[1]||p[0]!=p[2])return false;
        black+=p[0]==0;
    }
    return black>count/2&&black<count;
}
inline bool expand(unsigned char* data,size_t count){
    if(!intensityMask(data,count))return false;
    for(size_t i=0;i<count;++i){
        auto* p=data+4*i;
        p[3]=p[0];
        p[0]=p[1]=p[2]=255;
    }
    return true;
}

// The native m_ehl template samples a color signal (_ehl_col). Feeding it
// white RGB with the coverage only in A makes the entire iris turn white.
// Keep that straight-alpha representation for previews and cutout fallbacks,
// but emit zero RGB outside the glint on the private native texture.
enum class NativeMask { Unchanged, OpaqueGray, WhiteAlpha };
inline NativeMask encodeNative(unsigned char* data,size_t count){
    if(!data||!count||count>4096u*4096u)return NativeMask::Unchanged;
    if(intensityMask(data,count)){
        for(size_t i=0;i<count;++i)data[4*i+3]=data[4*i];
        return NativeMask::OpaqueGray;
    }
    // Only reverse the downloader's white RGB / sparse coverage mask.
    // Preserve authored pigments, even in pixels with fractional coverage.
    size_t empty=0;
    for(size_t i=0;i<count;++i){
        const auto* p=data+4*i;
        if(p[0]!=255||p[1]!=255||p[2]!=255)return NativeMask::Unchanged;
        empty+=p[3]==0;
    }
    if(empty<=count/2||empty==count)return NativeMask::Unchanged;
    for(size_t i=0;i<count;++i){
        auto* p=data+4*i;
        p[0]=p[1]=p[2]=p[3];
    }
    return NativeMask::WhiteAlpha;
}

// Preview surfaces beneath the highlight have already passed the depth
// and alpha tests. Preserve the fractional edge of the specular spot.
inline uint32_t over(uint32_t base,uint32_t color,unsigned alpha){
    uint32_t result=0xff000000;
    for(int shift:{0,8,16}){
        auto a=(base>>shift)&255u,b=(color>>shift)&255u;
        result|=((a*(255-alpha)+b*alpha+127)/255)<<shift;
    }
    return result;
}
}
