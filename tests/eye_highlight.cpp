#include "ExternalEyeHighlight.hpp"
#include <array>
#include <cassert>
#include <string_view>

using namespace GakuActors::EyeHighlight;
using namespace std::literals;

int main(){
    assert(faceLine("mtl_chr_Eyebrow_00.001"));
    assert(faceLine("mtl_chr_Eyelash_01"));
    assert(!faceLine("mtl_chr_eyelash_alpha"));
    assert(!faceLine("mtl_chr_eye_01"));
    assert(classify("SEKAI","mtl_chr_eye_00")==Layer::Iris);
    assert(classify("SEKAI","MTL_CHR_EHL_11.001")==Layer::Highlight);
    assert(classify("SEKAI","mtl_chr_ehl")==Layer::Highlight);
    for(auto name:{"mtl_chr_eyelash_00","mtl_chr_eye_brow","mtl_chr_ehl_","mtl_chr_ehl_.001",
                   "mtl_chr_ehl_00.more","mtl_chr_ehl_00.","Face","mtl_chr_hair_00"})
        assert(classify("SEKAI",name)==Layer::None);
    for(auto source:{"","MLTD","SCSP","CGSS","PMX","UMA"})
        assert(classify(source,"mtl_chr_ehl_00")==Layer::None);

    auto iris=route(Layer::Iris,true,true,true);
    auto ehl=route(Layer::Highlight,true,true,true);
    assert(iris.material=="m_eye"sv&&iris.queue==2002&&!iris.clip);
    assert(ehl.material=="m_ehl"sv&&ehl.queue==2204&&!ehl.clip);
    assert(!route(Layer::Iris,false,true,true).material);
    assert(route(Layer::Highlight,true,false,true).material=="m_eye"sv);
    auto clip=route(Layer::Highlight,false,false,true);
    assert(clip.clip&&clip.material=="m_hirco"sv);
    assert(!route(Layer::Highlight,false,false,false).material);
    assert(!route(Layer::None,true,true,true).material);

    using Pixel=std::array<unsigned char,4>;
    static_assert(litRamp==Pixel{255,255,255,0});
    // SCSP composite, separate iris/white and SEKAI iris share a base
    // policy, even when the fallback glint also uses m_eye.
    for(auto material:{"m_eye","m_ebs"}){
        assert(useLitRamp(material,true,Layer::None,false));
        assert(followFace("SCSP",material,true,Layer::None,false));
        assert(!followFace("SCSP",material,true,Layer::Highlight,false));
        assert(!followFace("SCSP",material,false,Layer::None,false));
        assert(!followFace("SCSP",material,true,Layer::None,true));
        for(auto profile:{"PMX","SEKAI","UMA","CGSS","MLTD"})
            assert(!followFace(profile,material,true,Layer::None,false));
        assert(!useLitRamp(material,false,Layer::None,false));
        assert(!useLitRamp(material,true,Layer::None,true));
    }
    assert(useLitRamp(iris.material,true,Layer::Iris,false));
    assert(!useLitRamp(route(Layer::Highlight,true,false,true).material,true,Layer::Highlight,false));
    for(auto material:{"m_fce","m_fcp","m_hir","m_hirco","m_ehl","m_bdy"})
        assert(!useLitRamp(material,true,Layer::None,false));
    constexpr Pixel black{0,0,0,255},gray{91,91,91,255},white{255,255,255,255};
    auto source=std::array{black,black,black,gray,white};
    auto image=source;
    assert(!intensityMask(nullptr,1)&&!intensityMask(black.data(),0));
    assert(expand(image[0].data(),image.size()));
    for(size_t i=0;i<image.size();++i)
        assert((image[i]==Pixel{255,255,255,source[i][0]}));
    // Already converted, colored, partially transparent, uniform and half-black.
    auto unchanged=[](auto value){
        auto copy=value;
        assert(!expand(value[0].data(),value.size())&&value==copy);
    };
    unchanged(image);
    unchanged(std::array{black,black,black,Pixel{92,91,91,255}});
    unchanged(std::array{black,black,black,Pixel{91,91,91,254}});
    unchanged(std::array{black,black,black,black});
    unchanged(std::array{black,black,gray,white});
    auto old=source,converted=image;
    assert(encodeNative(old[0].data(),old.size())==NativeMask::OpaqueGray);
    assert(encodeNative(converted[0].data(),converted.size())==NativeMask::WhiteAlpha);
    assert(old==converted);
    for(size_t i=0;i<old.size();++i)for(auto v:old[i])assert(v==source[i][0]);
    assert(encodeNative(nullptr,1)==NativeMask::Unchanged);
    assert(encodeNative(old[0].data(),old.size())==NativeMask::Unchanged);
    for(auto tinted:{Pixel{18,19,20,90},Pixel{90,90,90,254},Pixel{255,254,255,255}}){
        auto custom=image;
        custom[3]=tinted;
        auto copy=custom;
        assert(encodeNative(custom[0].data(),custom.size())==NativeMask::Unchanged);
        assert(copy==custom);
    }
    assert(over(0xff102030,0xffffffff,0)==0xff102030);
    assert(over(0xff102030,0xffffffff,255)==0xffffffff);
    assert(over(0xff102030,0xffffffff,128)==0xff889098);
}
