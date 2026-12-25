#pragma once
#include "PmxAdaptation.hpp"

namespace GakuActors::pmx_model {
enum class Finish { Fabric,Skin,Neck,Metal,Feather,Face,Hair,Eye,Detail };
using Texel=std::array<unsigned char,4>;
inline Finish finish(const ExternalPart& p){
    switch(p.pmxSurface){
        case Surface::Hair:return Finish::Hair;
        case Surface::Face:return Finish::Face;
        case Surface::Skin:return Finish::Skin;
        case Surface::Iris:case Surface::White:return Finish::Eye;
        case Surface::Body:break;
        default:return Finish::Detail;
    }
    auto n=folded(p.authoredName+" "+p.pmxEnglish);
    if(containsAny(n,{"metal","gold","silver","金属","金屬","メタル","銀色","bracelet","手链","手鏈","链条","チェーン"}))return Finish::Metal;
    if(containsAny(n,{"wing","feather","羽","翅膀","翼"})||p.attachment==ExternalPart::Attachment::Wings)return Finish::Feather;
    if(containsAny(n,{"necklace","choker","颈饰","頸飾","首飾","neck accessory","neck_accessory","armband","手袋","glove","sleeve","stocking","armour","armor","肌着"}))return Finish::Fabric;
    if(containsAny(n,{"neck","脖","首元","頸","颈"}))return Finish::Neck;
    for(auto name:{folded(p.authoredName),folded(p.pmxEnglish)})
        if(name=="手"||name=="手足"||name=="手肌"||name=="腕"||name=="hands"||name=="hand"||name=="arms"||name=="legs")
            return Finish::Skin;
    if(containsAny(n,{"skin","肌","皮肤","皮膚","胳膊","素体","素肌","腕肌","手臂"}))return Finish::Skin;
    return Finish::Fabric;
}
// Definition channels are linear bytes. Shade and highlight are sRGB.
// Preserve the source palette rather than transferring donor UV artwork.
inline Texel definition(Finish f,int specular=0){
    switch(f){
        case Finish::Neck:return {0,127,0,0};
        case Finish::Skin:return {125,127,0,0};
        case Finish::Metal:return {127,180,96,50};
        case Finish::Hair:return {128,32,0,0};
        case Finish::Face:return {188,128,0,0};
        case Finish::Eye:return {140,180,0,0};
        case Finish::Feather:return {96,80,0,0};
        case Finish::Fabric:return {64,static_cast<unsigned char>(112+std::clamp(specular,0,48)),0,0};
        default:return {128,0,0,0};
    }
}
inline Texel shadeTexel(Texel c,Finish f){
    std::array<int,3> ratio{86,85,90};
    unsigned char alpha=0;
    switch(f){
        case Finish::Face:case Finish::Skin:case Finish::Neck:ratio={98,84,83};alpha=255;break;
        case Finish::Hair:ratio={90,85,92};break;
        case Finish::Eye:ratio={48,46,54};break;
        case Finish::Metal:ratio={77,78,84};break;
        case Finish::Feather:ratio={91,88,95};break;
        case Finish::Detail:return c;
        default:break;
    }
    for(int i=0;i<3;i++){
        // Keep pigment detail in dark strands and dark fabrics.
        int gain=ratio[i]+(100-ratio[i])*std::max(0,96-int(c[i]))/160;
        c[i]=static_cast<unsigned char>((int(c[i])*gain+50)/100);
    }
    c[3]=alpha;return c;
}
inline Texel hairHighlight(Texel c){
    for(int i=0;i<3;i++)c[i]=static_cast<unsigned char>((int(c[i])+3*245)/4);
    c[3]=255;return c;
}
inline Texel hairDefinition(Texel c,int response,int gloss){
    static const auto srgb=[]{
        std::array<unsigned char,256> table{};
        for(int i=0;i<256;i++){
            float x=i/255.f;
            table[i]=static_cast<unsigned char>(.5f+255*(x<=.0031308f?12.92f*x:1.055f*std::pow(x,1.f/2.4f)-.055f));
        }
        return table;
    }();
    int luma=(c[0]*54+c[1]*183+c[2]*19)/256;
    return {srgb.at(response),srgb[32],0,static_cast<unsigned char>(gloss*luma/255)};
}
}
