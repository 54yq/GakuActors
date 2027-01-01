#pragma once
#include "PmxAdaptation.hpp"
#include "ExternalSkinLight.hpp"
#include <tuple>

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
// A static PMX may group the head, lips, lashes and inner mouth in one
// material. Look for a single bilateral lip island below a complete face.
// Use authored PMX indices: separate parts can share positions across a UV cut.
struct StaticFace {
    RigPoint anchor{};
    float chin{};
    std::vector<unsigned char> skin;
    bool identify(const ExternalPart& part,const std::vector<int>& ids){
        *this={};
        if(part.pmxSurface!=Surface::Face||!part.morphs.empty()||ids.size()!=part.vertices.size()||
           ids.size()<300||ids.size()%3||ids.size()>150000||part.normals.size()!=ids.size())return false;
        std::map<int,int> parent;
        auto root=[&](int id){
            while(parent.at(id)!=id){
                parent[id]=parent.at(parent.at(id));id=parent[id];
            }
            return id;
        };
        for(size_t i=0;i<ids.size();i+=3){
            for(int k=0;k<3;++k)parent.emplace(ids[i+k],ids[i+k]);
            for(int k=1;k<3;++k)parent[root(ids[i+k])]=root(ids[i]);
        }
        struct Bounds {RigPoint lo{10,10,10},hi{-10,-10,-10};int count{};};
        std::map<int,Bounds> bounds;
        for(size_t i=0;i<ids.size();++i){
            auto& b=bounds[root(ids[i])];++b.count;
            for(int k=0;k<3;++k){
                b.lo[k]=std::min(b.lo[k],part.vertices[i][k]);
                b.hi[k]=std::max(b.hi[k],part.vertices[i][k]);
            }
        }
        int face=-1,lip=-1;
        for(auto& [id,b]:bounds){
            if(b.count<300||b.lo[0]>-.045f||b.hi[0]<.045f||b.hi[1]-b.lo[1]<.09f||
               b.hi[2]<.05f||b.hi[2]>.14f||b.lo[1]<1||b.lo[1]>1.85f)continue;
            if(face!=-1)return false;
            face=id;
        }
        if(face<0)return false;
        auto& head=bounds.at(face);
        // A centered tongue or oral cavity can also have lip-like bounds.
        // Only the exposed lip patch lies entirely forward of the chin.
        float level=0,depth=0;
        if(!SkinLight::Jaw::landmark(part.vertices,level,depth))return false;
        for(auto& [id,b]:bounds){
            float w=b.hi[0]-b.lo[0],h=b.hi[1]-b.lo[1],center=(b.hi[1]+b.lo[1])*.5f;
            if(id==face||b.count<60||w<.038f||w>.082f||h<.015f||h>.05f||
               std::abs(b.lo[0]+b.hi[0])>.003f||b.lo[2]<depth||
               b.hi[2]>head.hi[2]||head.hi[2]-b.hi[2]>.022f||
               center-head.lo[1]<.02f||center-head.lo[1]>.055f)continue;
            if(lip!=-1)return false;
            lip=id;
        }
        if(lip<0)return false;
        auto& mouth=bounds.at(lip);
        anchor={0,(mouth.lo[1]+mouth.hi[1])*.5f,mouth.hi[2]};
        chin=head.lo[1];
        skin.resize(ids.size());
        for(size_t i=0;i<ids.size();++i){
            int id=root(ids[i]);skin[i]=id==face||id==lip;
        }
        return true;
    }
};

// A PMX can split a single continuous jaw between the face and a separate
// neck atlas. JawSeam has already verified shared edges and head/neck bones.
// Publish the same fitted direction at both ends before BDEF captures it.
// Do not smooth neighbouring skin, move a vertex, or extend onto a collar.
inline size_t joinJaw(const ExternalPart& part,const SkinLight::JawSeam::Corners& seam,
                      std::vector<RigPoint>& normals,std::vector<float>& neck,
                      std::vector<Texel>& colors){
    const auto kind=finish(part);
    const bool face=kind==Finish::Face;
    const size_t count=part.vertices.size();
    if((!face&&kind!=Finish::Neck&&kind!=Finish::Skin)||part.attachment!=ExternalPart::Attachment::None||
       part.normals.size()!=count||colors.size()!=count||(!normals.empty()&&normals.size()!=count)||
       (!neck.empty()&&neck.size()!=count))return 0;
    size_t joined=0;
    for(const auto& [i,n]:seam){
        if(size_t(i)>=count||!(SkinLight::dot(part.normals[i],n)>.5f)||
           !(std::abs(SkinLight::dot(n,n)-1.f)<.01f))continue;
        if(normals.empty())normals=part.normals;
        normals[i]=n;
        // The face mask is feathered to full strength on this edge. Give
        // its downward-facing counterpart the same bilinear UV gutter.
        // Upright necks and custom control strengths remain independent.
        if(!face&&!neck.empty()&&n[1]<-.55f)neck[i]=1.f;
        // A rim light on only one side traces an artificial line. Keep
        // the depth bias, silhouette width and other colour channels.
        colors[i][3]&=15;
        ++joined;
    }
    return joined;
}
// Some PMX exporters repeat part of the preceding body mesh to give skin
// its own toon response. Material alpha stays 1, coverage is in the PNG.
// Check the expanded source corners before fitting or adding fabric backs.
// This only opts into alpha inspection. Opaque images still use m_bdy.
inline bool bodyMaskCandidate(const ExternalPart& base,const ExternalPart& top){
    auto valid=[](const ExternalPart& p){
        size_t n=p.vertices.size();
        return n&&n%3==0&&p.normals.size()==n&&p.uv.size()==n&&p.skin.size()==n&&
            p.attachment==ExternalPart::Attachment::None&&p.morphs.empty()&&
            (p.pmxSurface==Surface::Body||p.pmxSurface==Surface::Skin)&&
            !p.texture.empty()&&p.diffuse[3]>=.999f;
    };
    if(!valid(top)||!valid(base)||top.texture==base.texture||
       top.vertices.size()>base.vertices.size()||finish(top)!=Finish::Skin)return false;
    auto triangle=[](const ExternalPart& p,size_t i){
        auto corner=[&](size_t j){
            auto& w=p.skin[j];
            return std::tuple{p.vertices[j],p.normals[j],p.uv[j],std::to_array(w.index),std::to_array(w.weight)};
        };
        auto a=corner(i),b=corner(i+1),c=corner(i+2);
        // Permit cyclic index shifts, never reverse the winding.
        if(b<a&&b<c)return std::array{b,c,a};
        if(c<a&&c<b)return std::array{c,a,b};
        return std::array{a,b,c};
    };
    std::set<decltype(triangle(top,0))> missing;
    for(size_t i=0;i<top.vertices.size();i+=3)missing.insert(triangle(top,i));
    for(size_t i=0;i<base.vertices.size()&&!missing.empty();i+=3)missing.erase(triangle(base,i));
    return missing.empty();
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
