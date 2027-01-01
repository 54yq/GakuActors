#pragma once
#include "ExternalLiveFace.hpp"
#include "ExternalEyeHighlight.hpp"
#include "ExternalSurfaceFit.hpp"
#include "ExternalSkinLight.hpp"
#include <limits>
#include <map>

namespace GakuActors {
// A moving lip strip must not project a second line onto the face.
// It still receives the same hand and stage shadows as the cheek.
enum class ShadowSurface { Solid, Face, Mouth, Overlay };
struct ShadowResponse { int castMode;bool receive; };
inline ShadowResponse SurfaceShadow(ShadowSurface surface,bool cast,bool twoSided,bool faceReceive){
    switch(surface){
        case ShadowSurface::Overlay:return {0,false};
        case ShadowSurface::Mouth:return {0,faceReceive};
        default:return {cast?(twoSided?2:1):0,surface!=ShadowSurface::Face||faceReceive};
    }
}

// The native body pass can crush low-value pigment even when the shadow
// map is inactive. Limit the transfer to atlases with broad dark coverage.
// Work in encoded RGB, preserving hue, black, alpha and the upper half.
inline size_t FitDarkFabric(unsigned char* rgba,size_t pixels){
    if(!rgba||pixels<64||pixels>4096*4096)return 0;
    size_t solid=0,dark=0;
    for(size_t i=0;i<pixels;++i){
        auto p=rgba+i*4;
        if(p[3]<240)continue;
        ++solid;
        int v=std::max({p[0],p[1],p[2]});
        if(v>=8&&v<80)++dark;
    }
    if(solid<64||dark*5<=solid)return 0;
    // Fade in between 20% and 40% so sparse trims remain untouched.
    float strength=std::min(1.f,float(dark)*5/solid-1.f);
    size_t changed=0;
    for(size_t i=0;i<pixels;++i){
        auto p=rgba+i*4;
        int v=std::max({p[0],p[1],p[2]});
        if(!p[3]||!v||v>=128)continue;
        float t=1.f-v/128.f;
        float gain=1.f+strength*t*t;
        if(int(v*gain+.5f)==v)continue;
        for(int c=0;c<3;++c)p[c]=static_cast<unsigned char>(p[c]*gain+.5f);
        ++changed;
    }
    return changed;
}

// Restrict cutouts to authored opacity surfaces. Base alpha elsewhere
// can be a lighting mask, particularly on hair and eyes.
inline bool CutoutHint(std::string mesh,std::string texture){
    for(auto* s:{&mesh,&texture})
        for(auto& c:*s)if(c>='A'&&c<='Z')c+=('a'-'A');
    return mesh.starts_with("opacity")||mesh.ends_with("_cutout")||
           texture.ends_with("cut")||texture.ends_with("_cutout");
}
inline bool HasCoverageMask(const unsigned char* rgba,size_t pixels){
    if(!rgba||pixels<4)return false;
    size_t empty=0,solid=0;
    for(size_t i=0;i<pixels;++i){
        empty+=rgba[4*i+3]<16;solid+=rgba[4*i+3]>239;
    }
    return empty>pixels/200&&solid>pixels/200&&(empty+solid)>pixels/2;
}
// Keep the authored coverage and every visible texel. A black RGB gutter
// in an alpha atlas otherwise bleeds into the first mip levels before
// the native shader gets to test coverage. Work on Unity's upload copy.
inline size_t PadCutoutEdges(unsigned char* rgba,int width,int height){
    if(!rgba||width<=0||height<=0||int64_t(width)*height>4096*4096)return 0;
    const int count=width*height;
    std::vector<unsigned char> distance(count,255);
    for(int i=0;i<count;++i)if(rgba[4*i+3]>=128)distance[i]=0;
    size_t padded=0;
    for(int step=1;step<=3;++step){
        size_t before=padded;
        for(int i=0;i<count;++i){
            auto p=rgba+4*i;
            if(distance[i]!=255||p[3]||p[0]||p[1]||p[2])continue;
            int sum[3]{},n=0;
            auto add=[&](int j){
                if(distance[j]>=step)return;
                for(int c=0;c<3;++c)sum[c]+=rgba[4*j+c];
                ++n;
            };
            if(i%width)add(i-1);
            if(i%width!=width-1)add(i+1);
            if(i>=width)add(i-width);
            if(i+width<count)add(i+width);
            if(!n)continue;
            for(int c=0;c<3;++c)p[c]=static_cast<unsigned char>(sum[c]/n);
            distance[i]=static_cast<unsigned char>(step);
            ++padded;
        }
        if(before==padded)break;
    }
    return padded;
}
// A skin-weight cut is not a lighting boundary. Rasterize the throat
// coefficient in the source UVs and return to body bias above the collar.
inline std::vector<float> ThroatField(const ExternalPart& p,float chin){
    constexpr int side=256;
    if(!p.neckSurface||p.uv.size()!=p.vertices.size()||!(chin>1&&chin<1.9f))return {};
    std::vector<float> mask(side*side);
    size_t budget=side*side*16;
    bool covered=false;
    for(size_t j=2;j<p.triangles.size();j+=3){
        int i=p.triangles[j-2],k=p.triangles[j-1],l=p.triangles[j];
        auto a=p.uv.at(i),b=p.uv.at(k),c=p.uv.at(l);
        for(auto* v:{&a,&b,&c})for(auto& f:*v){
            if(!(f>=-.001f&&f<=1.001f))return {};
            f=f*side-.5f;
        }
        float u=b[0]-a[0],v=b[1]-a[1],s=c[0]-a[0],t=c[1]-a[1],det=u*t-s*v;
        if(std::abs(det)<1e-6f)continue;
        int x0=std::max(0,int(std::min({a[0],b[0],c[0]}))),x1=std::min(side-1,int(std::max({a[0],b[0],c[0]})));
        int y0=std::max(0,int(std::min({a[1],b[1],c[1]}))),y1=std::min(side-1,int(std::max({a[1],b[1],c[1]})));
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            if(!budget--)return {};
            float dx=x-a[0],dy=y-a[1],r=(dx*t-dy*s)/det,q=(u*dy-v*dx)/det;
            if(r<0||q<0||r+q>1)continue;
            float h=p.vertices[i][1]*(1-r-q)+p.vertices[k][1]*r+p.vertices[l][1]*q;
            float f=std::clamp((h-chin+.037f)/.036f,0.f,1.f);
            auto& w=mask[y*side+x];w=std::max(w,f*f*(3-2*f));covered=true;
        }
    }
    if(!covered)return {};
    auto result=mask;
    for(int y=1;y<side-1;++y)for(int x=1;x<side-1;++x){
        int i=y*side+x;
        if(!mask[i])for(int k:{-1,1,-side,side})result[i]=std::max(result[i],mask[i+k]);
    }
    return result;
}
// Build a local mask from the chin band in bind space. The face atlas
// also contains mouth and ear islands, so never infer the band from UV.y.
inline std::vector<float> ChinField(const ExternalPart& p){
    constexpr int side=128;
    if(p.uv.size()!=p.vertices.size()||p.normals.size()!=p.vertices.size())return {};
    float front=0,chin=2;
    for(auto v:p.vertices)if(std::abs(v[0])<.012f)front=std::max(front,v[2]);
    if(front<.05f||front>.16f)return {};
    for(auto v:p.vertices)if(std::abs(v[0])<.012f&&v[2]>.48f*front)chin=std::min(chin,v[1]);
    if(chin<1.f||chin>1.85f)return {};
    std::vector<float> mask(side*side);
    bool any=false;
    for(size_t i=0;i<p.vertices.size();++i){
        auto v=p.vertices[i];auto uv=p.uv[i];
        if(v[2]<.13f*front||v[1]<chin-.004f||p.normals[i][1]>-.18f||
           !(uv[0]>=0&&uv[0]<=1&&uv[1]>=0&&uv[1]<=1))continue;
        // Keep the front of the chin unchanged. Fade along the rising
        // side of the mandible instead of clipping it at a fixed height.
        float lateral=std::clamp((std::abs(v[0])-.024f)/.028f,0.f,1.f);
        float weight=std::clamp((chin+.038f+.009f*lateral-v[1])/.019f,0.f,1.f)*
                     std::clamp((.084f-std::abs(v[0]))/.022f,0.f,1.f);
        if(!weight)continue;
        float x=uv[0]*side-.5f,y=uv[1]*side-.5f;
        for(int j=std::max(0,int(y)-8);j<=std::min(side-1,int(y)+8);j++)
            for(int k=std::max(0,int(x)-8);k<=std::min(side-1,int(x)+8);k++){
                float t=std::clamp((64-(j-y)*(j-y)-(k-x)*(k-x))/48.f,0.f,1.f);
                auto& value=mask[j*side+k];
                value=std::max(value,weight*t*t*(3-2*t));
            }
        any=true;
    }
    if(!any)return {};
    return mask;
}
// Compare the source triangles before fitting. A second export of the same
// cavity can have a different index order, split normals and winding.
inline std::set<size_t> DuplicateCavities(const ExternalRig& rig){
    using Triangle=std::array<RigPoint,3>;
    auto key=[](const ExternalPart& p,size_t j){
        Triangle t;
        for(size_t k=0;k<3;k++)t[k]=p.vertices.at(p.triangles[j+k]);
        std::sort(t.begin(),t.end());return t;
    };
    std::set<size_t> result;
    for(size_t i=0;i<rig.parts.size();++i){
        const auto& p=rig.parts[i];
        if(FaceKey(p.meshName)!="mouth_inner"||p.triangles.empty()||p.triangles.size()%3)continue;
        for(auto& face:rig.parts){
            if(FaceKey(face.meshName)!="face"||face.texture!=p.texture||
               face.triangles.size()<=p.triangles.size()||face.triangles.size()%3)continue;
            std::multiset<Triangle> missing;
            for(size_t j=0;j<p.triangles.size();j+=3)missing.insert(key(p,j));
            for(size_t j=0;j<face.triangles.size()&&!missing.empty();j+=3){
                auto it=missing.find(key(face,j));
                if(it!=missing.end())missing.erase(it);
            }
            if(missing.empty()){result.insert(i);break;}
        }
    }
    return result;
}
// Older SCSP cards may predate jaw_ribbons.py. Keep the source vertices,
// morphs, weights and the central nose ink. Only filter triangles when both
// separate jaw strips and their mirror agree with the authored layout.
inline std::vector<int> NoseInkTriangles(const ExternalPart& part){
    if(FaceKey(part.meshName)!="faceline"||part.vertices.empty()||part.triangles.size()%3)return {};
    float low=part.vertices.front()[1],high=low,radius=0;
    for(auto p:part.vertices){
        low=std::min(low,p[1]);high=std::max(high,p[1]);radius=std::max(radius,std::abs(p[0]));
    }
    float height=high-low;
    if(radius<=.025f||radius>=.10f||height<=.02f||height>=.12f)return {};
    int sides[2]{};float bottom[2]{high,high},outer[2]{};
    std::vector<int> nose;
    for(size_t i=0;i<part.triangles.size();i+=3){
        int group=-1;
        for(size_t j=i;j<i+3;j++){
            auto p=part.vertices.at(part.triangles[j]);
            int side=std::abs(p[0])<.10f*radius&&p[1]>low+.65f*height?2:
                     p[0]>.15f*radius?0:p[0]<-.15f*radius?1:-1;
            if(side<0||(group!=-1&&group!=side))return {};
            group=side;
            if(side==2)nose.push_back(part.triangles[j]);
            else{
                sides[side]++;bottom[side]=std::min(bottom[side],p[1]);
                outer[side]=std::max(outer[side],std::abs(p[0]));
            }
        }
    }
    if(!sides[0]||!sides[1]||std::min(sides[0],sides[1])<.8f*std::max(sides[0],sides[1])||
       std::max(bottom[0],bottom[1])>low+.1f*height||std::abs(outer[0]-outer[1])>.05f*radius)return {};
    return nose;
}

// A compact reference from VL's bind-space skin submeshes. Only directions
// survive the import. Never transfer vertex positions, UVs or blend shapes.
struct FaceLightReference {
    struct Sample {float x,y;RigPoint normal;};
    std::vector<Sample> samples,cheeks;
    bool prepare(const std::vector<RigPoint>& points,const std::vector<RigPoint>& normals,
                 const std::set<int>& skin){
        samples.clear();cheeks.clear();
        if(points.size()!=normals.size()||skin.size()<100)return false;
        float chin=10,front=0;
        for(int i:skin){
            const auto& p=points.at(i);
            if(std::abs(p[0])<.015f&&p[2]>.035f){chin=std::min(chin,p[1]);front=std::max(front,p[2]);}
        }
        if(!(chin>1&&chin<1.8f&&front>.06f&&front<.14f))return false;
        for(int i:skin){
            auto p=points[i],n=normals[i];
            // Keep oblique samples separate from the frontal and oral field.
            float h=p[1]-chin-.033f;
            if(std::abs(p[0])>.025f&&p[2]>.012f&&h>-.022f&&h<.079f&&
               n[2]>.35f&&n[0]*p[0]>0&&n[1]>-.8f)
                cheeks.push_back({p[0],h,n});
            if(p[2]<front-.04f||n[2]<.70f||std::abs(p[0])>.062f||
               p[1]<chin+.006f||p[1]>chin+.113f)continue;
            samples.push_back({p[0],p[1]-chin-.033f,n});
        }
        if(samples.size()<120)samples.clear();
        return !samples.empty();
    }
    bool lookup(float x,float y,RigPoint& result)const{
        return interpolate(samples,x,y,result);
    }
    static bool interpolate(const std::vector<Sample>& field,float x,float y,RigPoint& result){
        RigPoint sum{};float weights=0;
        for(const auto& s:field){
            float dx=s.x-x,dy=s.y-y;
            float w=1-(dx*dx+dy*dy)/.000225f;
            if(w<=0)continue;
            w*=w;weights+=w;
            for(int k=0;k<3;++k)sum[k]+=w*s.normal[k];
        }
        if(weights<.5f)return false;
        float len=std::sqrt(sum[0]*sum[0]+sum[1]*sum[1]+sum[2]*sum[2]);
        if(!std::isfinite(len)||len<.5f*weights)return false;
        for(int k=0;k<3;k++)result[k]=sum[k]/len;
        return true;
    }
};

// Native oral islands use one shading direction, even on the underside of
// the tongue. Never change winding, authored morphs or the lip ink.
inline bool FitOralLight(const ExternalPart& part,const FaceLightReference& ref,
                         std::vector<RigPoint>& out){
    if(part.vertices.empty()||part.normals.size()!=part.vertices.size())return false;
    RigPoint direction{};
    if(!ref.lookup(0,0,direction)||direction[2]<.9f||std::abs(direction[0])>.1f)return false;
    out.assign(part.vertices.size(),direction);
    return true;
}

// Estimate the native central lighting field relative to the lip seam.
// Use only the front surface, with a soft falloff before eyes and jaw.
inline RigPoint FaceLipAnchor(const ExternalPart& part){
    auto it=std::find_if(part.morphs.begin(),part.morphs.end(),[](auto& m){return FaceKey(m.name)=="mouth_024";});
    if(it==part.morphs.end()||it->delta.size()!=part.vertices.size())return {};
    RigPoint anchor{};
    for(size_t i=0;i<part.vertices.size();i++){
        auto p=part.vertices[i];
        if(std::abs(p[0])<.006f&&it->delta[i][1]<-.002f&&p[2]>anchor[2])anchor=p;
    }
    return anchor;
}
inline size_t FitCentralLight(const ExternalPart& part,std::vector<RigPoint>& out,
                              const FaceLightReference* reference=nullptr,size_t* matched=nullptr,
                              float* lipHeight=nullptr,float strength=1.f,bool requireSample=false,
                              RigPoint anchor={},const std::vector<unsigned char>* skin=nullptr){
    if(part.normals.size()!=part.vertices.size()||(!out.empty()&&out.size()!=part.vertices.size())||
       (skin&&skin->size()!=part.vertices.size()))return 0;
    if(anchor[2]==0)anchor=FaceLipAnchor(part);
    if(anchor[2]<.035f)return 0;
    if(lipHeight)*lipHeight=anchor[1];
    if(out.empty())out=part.normals;
    auto smooth=[](float v){v=std::clamp(v,0.f,1.f);return v*v*(3-2*v);};
    size_t count=0;
    for(size_t i=0;i<part.vertices.size();i++){
        if(skin&&!(*skin)[i])continue;
        const auto& p=part.vertices[i];
        auto& n=out[i];
        float h=p[1]-anchor[1];
        float weight=smooth((.062f-std::abs(p[0]))/.021f)*smooth((.079f-h)/.021f)*
            smooth((h+.030f)/.014f)*smooth((p[2]-anchor[2]+.036f)/.017f);
        if(weight<=0||n[2]<0)continue;
        // Native face slots 8: y near -0.23 at the mouth, -0.12 at the
        // nose. Side normals spread slowly, independently of the lip rim.
        float x=std::clamp(p[0]*10.5f,-.60f,.60f);
        float y=-.23f+.19f*smooth((h-.007f)/.030f);
        RigPoint target{x,y,std::sqrt(1-x*x-y*y)};
        if(reference&&reference->lookup(p[0],h,target)){
            if(matched)++*matched;
        }else if(requireSample)continue;
        float dot=0;
        for(int k=0;k<3;k++)dot+=target[k]*n[k];
        weight*=smooth((1.f-dot)/.006f);
        if(weight<=0)continue;
        // Preserve central-region detection for outlines and the jaw mask.
        if(strength==0){++count;continue;}
        weight*=strength;
        float len=0;
        for(int k=0;k<3;k++){n[k]+=weight*(target[k]-n[k]);len+=n[k]*n[k];}
        if(len>1e-10f)for(auto& f:n)f/=std::sqrt(len);
        count++;
    }
    return count;
}
// FBX exporters can use one mesh label for the entire head, including
// lashes and overlays. Only the animated lip surface owns a skin field.
inline bool NativeFaceSkin(const ExternalPart& part,const std::string& profile){
    const auto name=FaceKey(part.meshName);
    if(profile=="PMX")return part.pmxSurface==ExternalPart::PmxSurface::Face;
    if(name!="face"&&name!="m_head"&&(name!="m_face"||profile=="SCSP"))return false;
    if(profile=="SEKAI")return !EyeHighlight::faceLine(part.authoredName)&&
        EyeHighlight::classify(profile,part.authoredName)==EyeHighlight::Layer::None&&
        FaceLipAnchor(part)[2]>=.035f;
    return true;
}

// The SCSP mask owns the colour transition. Fit only the lighting stream
// where we have a native donor, without replacing its UVs or the ink shell.
inline size_t FitScspFaceNormals(const ExternalPart& part,const FaceLightReference& face,
                                const SkinLight::Jaw& jaw,float centralStrength,float jawStrength,
                                std::vector<RigPoint>& out,size_t& matched,size_t& jawMatches){
    matched=jawMatches=0;
    if(face.samples.empty()||part.normals.size()!=part.vertices.size()||
       (centralStrength<=0&&jawStrength<=0))return 0;
    float lip=0;
    size_t central=FitCentralLight(part,out,&face,&matched,&lip,centralStrength,true);
    if(!matched){out.clear();return 0;}
    if(jawStrength>0&&!jaw.samples.empty()){
        std::vector<float> underside;
        SkinLight::JawContour contour;
        jawMatches=jaw.fit(part,out,underside,lip,jawStrength,&contour);
    }
    // Bridge the lateral falloff of FitCentralLight. Fade before the ear,
    // neck and jaw underside that share the same projected coordinates.
    if(centralStrength>0&&!face.cheeks.empty()){
        using SkinLight::smooth;
        for(size_t i=0;i<out.size();++i){
            const auto& p=part.vertices[i];
            const auto& n=part.normals[i];
            float x=std::abs(p[0]),h=p[1]-lip;
            if(p[0]*n[0]<=0||n[2]<0)continue;
            float w=smooth((x-.033f)/.015f)*smooth((h+.015f)/.015f)*
                    smooth((.068f-h)/.018f)*smooth((p[2]-.008f)/.012f)*
                    smooth((n[1]+.85f)/.20f);
            RigPoint target;
            if(w>0&&face.interpolate(face.cheeks,p[0],h,target))
                SkinLight::blend(out[i],target,w*centralStrength);
        }
    }
    return centralStrength>0?central:0;
}
// The outline pass extrudes raw tangent.xyz. Never overwrite lighting normals.
inline std::vector<RigPoint> ShellDirections(const ExternalPart& part){
    struct Fan { RigPoint direction{}; float angle{}; };
    std::map<RigPoint,std::vector<Fan>> fans;
    auto dot=[](RigPoint a,RigPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
    for(size_t t=0;t+2<part.triangles.size();t+=3){
        for(int i=0;i<3;++i){
            auto corner=[&](int j){return part.vertices.at(part.triangles[t+(i+j)%3]);};
            auto p=corner(0),a=corner(1),b=corner(2);
            for(int k=0;k<3;++k){a[k]-=p[k];b[k]-=p[k];}
            RigPoint n{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
            float area=std::sqrt(dot(n,n));
            if(area<1e-12f)continue;
            for(float& f:n)f/=area;
            const auto& normal=part.normals.at(part.triangles[t+i]);
            if(dot(n,normal)<0)for(float& f:n)f=-f;
            fans[p].push_back({n,std::atan2(area,dot(a,b))});
        }
    }
    auto result=part.normals;
    for(size_t i=0;i<part.vertices.size();++i){
        auto it=fans.find(part.vertices[i]);
        if(it==fans.end())continue;
        RigPoint sum{};
        for(const auto& f:it->second){
            if(dot(f.direction,part.normals[i])<=0)continue;
            for(int k=0;k<3;++k)sum[k]+=f.angle*f.direction[k];
        }
        float len=std::sqrt(dot(sum,sum));
        if(len>1e-6f)for(int k=0;k<3;++k)result[i][k]=sum[k]/len;
    }
    return result;
}

inline unsigned char ShellWidth(unsigned char blue,int width){
    return static_cast<unsigned char>((blue&240)|std::clamp(width,0,15));
}
// Derive the stream from the final per-vertex mask. In particular a split
// neck or a PMX skin surface must not advertise a width without a direction.
struct OutlineStream {
    std::vector<std::array<float,4>> tangents;
    size_t active{},rejected{},folds{};
    int peak{};
};
inline OutlineStream BuildOutline(const ExternalPart& part,
        std::vector<std::array<unsigned char,4>>& colors,float geometryWeight=1.f,bool guardFolds=false){
    OutlineStream out;
    if(colors.size()!=part.vertices.size()||part.normals.size()!=colors.size())
        throw std::runtime_error("Invalid outline vertex streams");
    if(std::none_of(colors.begin(),colors.end(),[](const auto& c){return (c[2]&15)!=0;}))return out;
    auto directions=ShellDirections(part);
    out.tangents.reserve(colors.size());
    for(size_t i=0;i<colors.size();++i){
        auto v=directions[i];
        if(geometryWeight<1.f)for(int k=0;k<3;++k)
            v[k]=part.normals[i][k]*(1-geometryWeight)+v[k]*geometryWeight;
        const float len=std::sqrt(SkinLight::dot(v,v));
        auto& blue=colors[i][2];
        if(!std::isfinite(len)||len<1.e-8f){
            if(blue&15)++out.rejected;
            blue=ShellWidth(blue,0);
            v={};
        }else{
            for(auto& f:v)f/=len;
        }
        out.tangents.push_back({v[0],v[1],v[2],1.f});
    }
    // Authored normals can cross the triangle plane at a sharp fold. A
    // back face extruded toward the camera then covers the garment itself.
    // Check the actual winding, not the sign-corrected fan used above.
    if(guardFolds)for(size_t t=0;t+2<part.triangles.size();t+=3){
        const auto& a=part.vertices.at(part.triangles[t]);
        const auto& b=part.vertices.at(part.triangles[t+1]);
        const auto& c=part.vertices.at(part.triangles[t+2]);
        RigPoint n{};
        for(int k=0;k<3;++k){
            int x=(k+1)%3,y=(k+2)%3;
            n[k]=(b[x]-a[x])*(c[y]-a[y])-(b[y]-a[y])*(c[x]-a[x]);
        }
        float area=std::sqrt(SkinLight::dot(n,n));
        if(area<1.e-12f)continue;
        for(int k=0;k<3;++k){
            int index=part.triangles[t+k];
            auto& blue=colors[index][2];
            const auto& d=out.tangents[index];
            if((blue&15)&&n[0]*d[0]+n[1]*d[1]+n[2]*d[2]<.05f*area){
                blue=ShellWidth(blue,0);
                ++out.folds;
            }
        }
    }
    for(const auto& color:colors){
        const int width=color[2]&15;
        if(width)++out.active;
        out.peak=std::max(out.peak,width);
    }
    if(!out.active)out.tangents.clear();
    return out;
}
// Opposing extrusion directions on a short web edge can reverse an entire
// triangle even when one corner has already been stopped by BuildOutline.
// Keep both ends stationary, taper one ring, and cover split UV corners.
inline void GuardWebOutline(const ExternalPart& p,const OutlineStream& hull,
        const std::vector<unsigned char>& hand,std::vector<std::array<unsigned char,4>>& colors){
    if(hull.tangents.size()!=p.vertices.size())return;
    const auto& tri=p.triangles;
    std::set<RigPoint> web,ring;
    for(size_t k=0;k+2<tri.size();k+=3){
        const int* f=tri.data()+k;
        if(!hand[f[0]]||!hand[f[1]]||!hand[f[2]])continue;
        float edge[3]{};
        for(int i=0;i<3;++i){
            auto& a=p.vertices[f[i]];auto& b=p.vertices[f[(i+1)%3]];
            for(int j=0;j<3;++j)edge[i]+=(a[j]-b[j])*(a[j]-b[j]);
        }
        float longest=std::max({edge[0],edge[1],edge[2]});
        for(int i=0;i<3;++i){
            int a=f[i],b=f[(i+1)%3];
            // Low four bits identify proximal digits in anatomical order.
            int digits=(hand[a]|hand[b])&15;
            if(!(digits&(digits>>1))||edge[i]>=.04f*longest)continue;
            auto& u=hull.tangents[a];auto& v=hull.tangents[b];
            if(u[0]*v[0]+u[1]*v[1]+u[2]*v[2]>=-.5f)continue;
            web.insert(p.vertices[a]);web.insert(p.vertices[b]);
        }
    }
    if(web.empty())return;
    for(size_t k=0;k+2<tri.size();k+=3){
        const int* f=tri.data()+k;
        if(!hand[f[0]]||!hand[f[1]]||!hand[f[2]])continue;
        if(web.contains(p.vertices[f[0]])||web.contains(p.vertices[f[1]])||web.contains(p.vertices[f[2]]))
            for(int j=0;j<3;++j)ring.insert(p.vertices[f[j]]);
    }
    // A long, thin face can bridge the first ring and the palm. When
    // fingers spread it can turn away from the view while the palm corner
    // continues to extrude towards it. Guard exactly one additional band.
    // Freeze the seed sets so the result cannot depend on triangle order.
    std::set<RigPoint> bridges;
    for(size_t k=0;k+2<tri.size();k+=3){
        const int* f=tri.data()+k;
        if(!hand[f[0]]||!hand[f[1]]||!hand[f[2]])continue;
        int digits=(hand[f[0]]|hand[f[1]]|hand[f[2]])&15;
        if(!(digits&(digits>>1)))continue;
        int nearCount=0;
        for(int j=0;j<3;++j)nearCount+=ring.contains(p.vertices[f[j]]);
        if(nearCount!=2)continue;
        RigPoint u{},v{},w{},normal{};
        for(int j=0;j<3;++j){
            u[j]=p.vertices[f[1]][j]-p.vertices[f[0]][j];
            v[j]=p.vertices[f[2]][j]-p.vertices[f[0]][j];
            w[j]=v[j]-u[j];
        }
        for(int j=0;j<3;++j)normal[j]=u[(j+1)%3]*v[(j+2)%3]-u[(j+2)%3]*v[(j+1)%3];
        auto squared=[](const RigPoint& x){return SkinLight::dot(x,x);};
        float longest2=std::max({squared(u),squared(v),squared(w)});
        // Altitude below a tenth of the longest edge, independent of units.
        if(squared(normal)>=.01f*longest2*longest2)continue;
        for(int j=0;j<3;++j)bridges.insert(p.vertices[f[j]]);
    }
    for(size_t i=0;i<hand.size();++i)if(hand[i]&&(ring.contains(p.vertices[i])||bridges.contains(p.vertices[i]))){
        auto& blue=colors[i][2];
        blue=ShellWidth(blue,web.contains(p.vertices[i])||bridges.contains(p.vertices[i])?0:std::min(3,blue&15));
    }
}
// Fit the shading frame after finger rails and pad fitting. For a body
// the unscaled outline directions already contain angle-weighted geometry
// normals. Recompute the same geometry if outlines were disabled.
inline size_t FitHandLight(const ExternalPart& p,const RigPlan& plan,
        const std::vector<unsigned char>* skin,const OutlineStream& hull,
        int width,std::vector<std::array<unsigned char,4>>& colors,
        std::vector<RigPoint>& normals,std::vector<float>& coverage){
    const size_t n=p.vertices.size();
    if(!n||p.neckSurface||p.skin.size()!=n||p.normals.size()!=n||colors.size()!=n||
       (skin&&skin->size()!=n)||(!normals.empty()&&normals.size()!=n)||
       (!coverage.empty()&&coverage.size()!=n))return 0;
    struct Joint {int side=-1;int ink=0;int root=0;};
    std::vector<Joint> joints(plan.targets.size());
    for(size_t i=0;i<joints.size();++i){
        std::string_view name=plan.targets[i];
        int side=name.starts_with("LeftHand")?0:name.starts_with("RightHand")?1:-1;
        if(side<0)continue;
        name.remove_prefix(side?9:8);
        if(name.empty()){joints[i]={side,15};continue;}
        char segment=name.back();name.remove_suffix(1);
        if(name!="Index"&&name!="Middle"&&name!="Ring"&&name!="Pinky"&&name!="Thumb")continue;
        if(segment>='1'&&segment<='3')joints[i]={side,segment=='1'?10:segment=='2'?5:3};
        if(segment=='1')joints[i].root=name=="Index"?1:name=="Middle"?2:name=="Ring"?4:name=="Pinky"?8:0;
    }
    struct Sample {size_t index;int side;float mass,ink;};
    std::vector<Sample> candidates;
    size_t total[2]{},bare[2]{};
    for(size_t i=0;i<n;++i){
        float mass[2]{},ink[2]{};
        const auto& w=p.skin[i];
        for(int k=0;k<4;++k)if(w.weight[k]>0&&size_t(w.index[k])<joints.size()){
            auto j=joints[w.index[k]];
            if(j.side<0)continue;
            mass[j.side]+=w.weight[k];ink[j.side]+=w.weight[k]*j.ink;
        }
        int s=mass[1]>mass[0];
        if(mass[s]<=.5f||mass[1-s]>.01f)continue;
        ++total[s];
        if(skin&&!(*skin)[i])continue;
        ++bare[s];
        candidates.push_back({i,s,mass[s],ink[s]/mass[s]});
    }
    std::vector<RigPoint> geometry;
    std::vector<unsigned char> changed,hand;
    size_t hits=0;
    for(auto [i,s,weight,ink]:candidates){
        // Reject isolated skin-coloured glove trim. A covered hand must not
        // borrow the other hand's evidence on the same atlas.
        if(bare[s]<12||(skin&&bare[s]*2<total[s]))continue;
        if(!hits){
            if(hull.tangents.size()!=n)geometry=ShellDirections(p);
            if(normals.empty())normals=p.normals;
            if(coverage.empty())coverage.resize(n);
            changed.resize(n);
            hand.resize(n);
        }
        hand[i]=16;
        const auto& w=p.skin[i];
        for(int k=0;k<4;++k)if(w.weight[k]>.05f&&size_t(w.index[k])<joints.size()){
            const auto& j=joints[w.index[k]];
            if(j.side==s)hand[i]|=static_cast<unsigned char>(j.root);
        }
        RigPoint g;
        if(geometry.empty())std::copy_n(hull.tangents[i].begin(),3,g.begin());
        else g=geometry[i];
        float t=SkinLight::smooth((weight-.5f)*2);
        float agreement=SkinLight::dot(normals[i],g);
        if(agreement>.55f&&agreement<.99999f)
            changed[i]=SkinLight::blend(normals[i],g,.70f*t*SkinLight::smooth((agreement-.55f)/.25f));
        coverage[i]=std::max(coverage[i],t);
        // Never re-enable a width rejected by the web or fold guard.
        auto& blue=colors[i][2];
        if((blue&15)&&width>0){
            int goal=std::min(width,int(ink+.5f));
            blue=ShellWidth(blue,int(std::lerp(float(blue&15),float(goal),t)+.5f));
        }
        ++hits;
    }
    if(!hits)return 0;
    if(width>0)GuardWebOutline(p,hull,hand,colors);
    // Keep every previously front-facing corner in its original hemisphere.
    for(size_t k=2;k<p.triangles.size();k+=3){
        int a=p.triangles[k-2],b=p.triangles[k-1],c=p.triangles[k];
        if(!changed[a]&&!changed[b]&&!changed[c])continue;
        RigPoint u{},v{},face{};
        for(int j=0;j<3;++j){u[j]=p.vertices[b][j]-p.vertices[a][j];v[j]=p.vertices[c][j]-p.vertices[a][j];}
        for(int j=0;j<3;++j)face[j]=u[(j+1)%3]*v[(j+2)%3]-u[(j+2)%3]*v[(j+1)%3];
        for(int i:{a,b,c})if(changed[i]&&SkinLight::dot(normals[i],face)*SkinLight::dot(p.normals[i],face)<=0)
            normals[i]=p.normals[i];
    }
    return hits;
}
using EyeUV=std::array<float,2>;
inline RigPoint EyePoint(const RigMatrix& m,const RigPoint& p){
    RigPoint q{};
    for(int k=0;k<3;++k)q[k]=m[k]*p[0]+m[4+k]*p[1]+m[8+k]*p[2]+m[12+k];
    return q;
}
// Compare the eye and head skin matrices on the same point. Subtracting
// in head space cancels stage translation, camera movement and head turns.
inline EyeUV IrisDisplacement(const RigMatrix& headInverse,const RigMatrix& headBind,
                              const RigMatrix& eyeWorld,const RigMatrix& eyeBind,RigPoint p){
    auto rest=EyePoint(headBind,p);
    auto current=EyePoint(headInverse,EyePoint(eyeWorld,EyePoint(eyeBind,p)));
    return {current[0]-rest[0],current[1]-rest[1]};
}
struct IrisPlane{
    RigPoint center{};
    EyeUV dx{},dy{};
    std::vector<EyeUV> uv;
    int side{};
    // Least squares, in metres. Fit separately for each eye and for its
    // reflection UVs: mirrored exports cannot share a signed offset.
    bool fit(const ExternalPart& part){
        if(part.vertices.size()<3||part.uv.size()!=part.vertices.size())return false;
        // FBX repeats corners per triangle. Fit on unique surface samples.
        std::map<RigPoint,EyeUV> samples;
        for(size_t i=0;i<part.vertices.size();++i)samples.emplace(part.vertices[i],part.uv[i]);
        if(samples.size()<3)return false;
        center={};
        double mean[2]{};
        for(auto& [p,t]:samples){
            for(int j=0;j<3;++j)center[j]+=p[j]/samples.size();
            for(int j=0;j<2;++j)mean[j]+=double(t[j])/samples.size();
        }
        side=center[0]>0;
        double xx=0,yy=0,xy=0,xu[2]{},yu[2]{};
        double xz=0,yz=0;
        for(auto& [p,t]:samples){
            if((p[0]>0)!=side)return false;
            double x=p[0]-center[0],y=p[1]-center[1];
            xz+=x*(p[2]-center[2]);yz+=y*(p[2]-center[2]);xx+=x*x;xy+=x*y;yy+=y*y;
            for(int c=0;c<2;++c){
                xu[c]+=x*(t[c]-mean[c]);yu[c]+=y*(t[c]-mean[c]);
            }
        }
        double det=xx*yy-xy*xy;
        if(!(det>1.e-12))return false;
        for(int c=0;c<2;c++){
            dx[c]=float((yy*xu[c]-xy*yu[c])/det);
            dy[c]=float((xx*yu[c]-xy*xu[c])/det);
            if(!std::isfinite(dx[c])||!std::isfinite(dy[c])||std::abs(dx[c])+std::abs(dy[c])>60)return false;
        }
        // Sample the eye transform at the iris, independent of tessellation.
        double jac=dx[0]*dy[1]-dx[1]*dy[0];
        if(!(std::abs(jac)>1.e-6))return false;
        double x=((.5-mean[0])*dy[1]-(.5-mean[1])*dy[0])/jac;
        double y=((.5-mean[1])*dx[0]-(.5-mean[0])*dx[1])/jac;
        if(x*x+y*y<.0009){
            center[0]+=float(x);center[1]+=float(y);
            center[2]+=float((x*(yy*xz-xy*yz)+y*(xx*yz-xy*xz))/det);
        }
        uv=part.uv;return true;
    }
    EyeUV sample(EyeUV base,EyeUV move,float shrink,float retract)const{
        if(move==EyeUV{}&&shrink==0&&retract==0)return base;
        move[0]-=.111f*center[0]*shrink;
        move[1]+=.001035f*shrink;
        for(int c=0;c<2;c++){
            float shift=std::clamp(dx[c]*move[0]+dy[c]*move[1],-.21f,.21f);
            float value=.5f+(base[c]-.5f-shift)/(1.f-.38f*shrink);
            // UV borders contain the source eye white (transparent on the
            // highlight). Clamp to avoid tiling during a full retraction.
            base[c]=std::lerp(std::clamp(value,.005f,.995f),.005f,retract);
        }
        return base;
    }
};
// Label UV islands before remapping the source eyelid bones.
inline std::vector<int> EyeIslands(const ExternalPart& p,const std::vector<std::string>& names){
    auto label=FaceKey(p.meshName);
    if(label!="m_face"&&label!="m_head")return {};
    std::map<std::pair<RigPoint,EyeUV>,int> ids;
    std::vector<int> parent;
    auto root=[&](int x){while(parent[x]!=x)x=parent[x]=parent[parent[x]];return x;};
    std::vector<int> id;
    for(auto i:p.triangles){
        auto [it,added]=ids.emplace(std::make_pair(p.vertices.at(i),p.uv.at(i)),int(parent.size()));
        if(added)parent.push_back(it->second);
        if(id.size()%3)parent[root(it->second)]=root(id.back());
        id.push_back(it->second);
    }
    struct Group{int flags{},side{};bool middle{},onlyLids=true;float low=100,high=-100,u=1,U=0,t=1,T=0;};
    std::map<int,Group> groups;
    for(size_t i=0;i<id.size();++i){
        auto& g=groups[root(id[i])];auto v=p.triangles[i];
        float x=p.vertices[v][0];g.side|=x>0?1:2;
        g.low=std::min(g.low,x);g.high=std::max(g.high,x);
        g.u=std::min(g.u,p.uv[v][0]);g.U=std::max(g.U,p.uv[v][0]);
        g.t=std::min(g.t,p.uv[v][1]);g.T=std::max(g.T,p.uv[v][1]);
        auto& w=p.skin.at(v);
        for(int j=0;j<4;++j)if(w.weight[j]>.0001f){
            auto k=FaceKey(names.at(w.index[j]));
            if(k=="eye_l"||k=="eye_r")g.flags|=8;
            if(k.starts_with("eye_bottom"))g.flags|=1;
            if(k.starts_with("eye_up"))g.flags|=2;
            if(k=="head")g.flags|=4;
            if(k.starts_with("eye_middle"))g.middle=true;
            g.onlyLids&=k.starts_with("eye_bottom_")||k.starts_with("eye_middle_")||
                        k.starts_with("eye_up_")||k.starts_with("eye_sub_");
        }
    }
    // Some sclerae are weighted to the middle and upper lid plus Head,
    // with no lower-lid influence. Only use that fallback for a bilateral
    // pair when there is no conventional white. A lash strip can span the
    // entire lid, but is thin in UV space or lacks the middle-lid weights.
    int canonical=0,alternate=0;
    for(const auto& [_,g]:groups){
        if(g.side==3||g.high-g.low>.09f||g.T-g.t<=.5f*(g.U-g.u))continue;
        if(g.flags==7)canonical|=g.side;
        if(g.flags==6&&g.middle)alternate|=g.side;
    }
    const bool useMiddle=!canonical&&alternate==3;
    // Some M_Face sclerae have no Head influence. Require one unambiguous
    // broad upper/middle/lower-lid island per side, sharing the same atlas
    // rectangle. A lash, brow or eye accessory must never become a white.
    auto lidOnly=[&](const Group& g){
        return label=="m_face"&&g.flags==3&&g.middle&&g.onlyLids&&g.side!=3&&
            g.high-g.low<=.09f&&g.U-g.u>.05f&&g.T-g.t>.05f&&
            g.T-g.t>.5f*(g.U-g.u)&&g.U-g.u>.5f*(g.T-g.t);
    };
    bool useLids=false;
    if(!canonical&&!alternate){
        const Group* pair[2]{};
        bool ambiguous=false;
        for(auto& [_,g]:groups)if(lidOnly(g)){
            auto& slot=pair[g.side-1];
            ambiguous|=slot!=nullptr;
            slot=&g;
        }
        if(!ambiguous&&pair[0]&&pair[1]){
            auto& a=*pair[0];auto& b=*pair[1];
            useLids=std::max({std::abs(a.u-b.u),std::abs(a.U-b.U),
                              std::abs(a.t-b.t),std::abs(a.T-b.T)})<.001f;
        }
    }
    int seen[3]{};
    for(auto& i:id){
        auto& g=groups[root(i)];
        bool white=g.flags==7||(useMiddle&&g.flags==6&&g.middle)||(useLids&&lidOnly(g));
        i=g.side==3||g.high-g.low>.09f?0:g.flags==8?2:white&&g.T-g.t>.5f*(g.U-g.u)?1:0;
        seen[i]|=g.side;
    }
    if(seen[1]!=3&&seen[2]!=3)return {};
    return id;
}
inline std::vector<std::vector<int>> EyeMasks(const ExternalRig& rig){
    std::vector<std::vector<int>> result;
    if(rig.profile!="CGSS"&&rig.profile!="UMA")return {};
    int sides[3]{};
    for(auto& p:rig.parts){
        auto& r=result.emplace_back(EyeIslands(p,rig.bones));
        for(size_t i=0;i<r.size();++i)sides[r[i]]|=p.vertices[p.triangles[i]][0]>0?1:2;
    }
    if(sides[1]!=3||sides[2]!=3)return {};
    return result;
}
inline void SplitEyeIslands(ExternalRig& rig,size_t index,const std::vector<int>& roles){
    if(roles.empty())return;
    auto& src=rig.parts.at(index);
    ExternalPart out[3];
    for(auto& dst:out){
        dst.texture=src.texture;dst.meshName=src.meshName;
        for(auto& m:src.morphs)dst.morphs.push_back({m.name,{}});
    }
    for(size_t i=0;i<src.triangles.size();++i){
        auto& dst=out[roles.at(i)];auto v=src.triangles[i];
        dst.triangles.push_back(int(dst.vertices.size()));
        dst.vertices.push_back(src.vertices.at(v));dst.normals.push_back(src.normals.at(v));
        dst.uv.push_back(src.uv.at(v));dst.appendSkin(src,v);
        for(size_t j=0;j<src.morphs.size();++j)dst.morphs[j].delta.push_back(src.morphs[j].delta.at(v));
    }
    out[1].meshName="ExternalSclera";out[2].meshName="ExternalIris";
    bool first=true;
    for(auto& p:out)if(!p.vertices.empty()){
        if(first){src=std::move(p);first=false;}
        else rig.parts.push_back(std::move(p));
    }
}
// The native face uses independent iris shrink and retract channels. Only
// transfer these to an isolated iris. Moving a textured sclera leaves holes.
// The UMA export has a separate upper lash strip (Eye_up_11..15).
// Preserve its authored width along the lid instead of flattening all
// vertices onto the sclera's closing curve. Run before target remapping.
inline size_t RestoreLashBand(ExternalRig& rig){
    for(auto& p:rig.parts)for(auto& m:p.morphs)
        if(FaceKey(m.name)=="sourcepose_a")return 0;
    if(rig.profile!="UMA")return 0;
    auto forwardBone=[&](const char* name){
        auto it=std::find(rig.bones.begin(),rig.bones.end(),name);
        return it==rig.bones.end()?0.f:rig.origins.at(it-rig.bones.begin())[2];
    };
    const float depthSign=forwardBone("Toe_L")<forwardBone("Ankle_L")?-1.f:1.f;
    size_t adjusted=0;
    for(auto& part:rig.parts){
        if(FaceKey(part.meshName)!="m_face"||part.skin.size()!=part.vertices.size())continue;
        std::map<RigPoint,std::vector<size_t>> band;
        std::set<RigPoint> rim;
        for(size_t i=0;i<part.skin.size();++i){
            auto& w=part.skin[i];
            float amount=0;
            for(int j=0;j<4;j++)if(w.weight[j]>0){
                auto k=FaceKey(rig.bones.at(w.index[j]));
                if(w.weight[j]>.5f&&k.starts_with("eye_up_0"))rim.insert(part.vertices[i]);
                if(k.starts_with("eye_up_1")&&k.size()>8&&k[8]>='1'&&k[8]<='5')amount+=w.weight[j];
            }
            if(amount>.5f)band[part.vertices[i]].push_back(i);
        }
        for(auto& morph:part.morphs){
            auto key=FaceKey(morph.name);
            if(!key.starts_with("eye_")||morph.delta.size()!=part.vertices.size())continue;
            auto original=morph.delta;
            for(auto& [v,indices]:band){
                float travel=std::abs(original[indices.front()][1]);
                if(travel<.001f)continue;
                // The dark strip is nearly edge-on. Its two rails have
                // equal height and different depth in the open eye.
                // Rotate that width into the image plane as the lid closes.
                float width=0;
                for(auto& [u,others]:band){
                    if(std::abs(u[0]-v[0])>.00065f||std::abs(u[1]-v[1])>.00065f)continue;
                    float dz=(u[2]-v[2])*depthSign;
                    if(std::abs(dz)>.004f&&std::abs(dz)<.015f)width=dz;
                }
                if(width==0)continue;
                float closure=std::clamp(travel/.019f,0.f,1.f);
                float gain=std::clamp(width*.33f,-.00035f,.0028f)*closure;
                // The upper strip lies on the curved eye socket. During
                // closure it needs clearance over the centre of the lid.
                float depth=v[2]*depthSign+std::max(0.f,width);
                for(auto& u:rim)if(u[0]*v[0]>0&&std::abs(u[0]-v[0])<.006f)
                    depth=std::max(depth,u[2]*depthSign-.22f*std::abs(u[0]-v[0]));
                // Match the forward contour of the moving lid. A constant
                // displacement leaves the centre hidden beneath the socket.
                float lift=std::min(.016f,depth-v[2]*depthSign+.0011f)*closure;
                for(auto i:indices){
                    morph.delta[i][1]+=gain;
                    morph.delta[i][2]+=lift*depthSign;
                    ++adjusted;
                }
            }
        }
    }
    return adjusted;
}
inline int AddIrisShapes(ExternalPart& p,const std::vector<float>& mask){
    if(mask.empty() || mask.size()!=p.vertices.size())return 0;
    for(auto& m:p.morphs)if(FaceKey(m.name).starts_with("iris_"))return 0;
    RigPoint center[2]{};
    float total[2]{};
    for(size_t i=0;i<mask.size();++i)if(mask[i]>.001f){
        auto& v=p.vertices[i];int s=v[0]>0;
        for(int j=0;j<3;j++)center[s][j]+=v[j]*mask[i];
        total[s]+=mask[i];
    }
    if(!total[0]&&!total[1])return 0;
    // Some older Blender exports push the iris several mm behind the white
    // during a partial blink. Keep eyelid closure, reserve depth for iris_002.
    for(auto& m:p.morphs){
        auto key=FaceKey(m.name);
        if(!key.starts_with("eye_")||m.delta.size()!=mask.size())continue;
        for(size_t i=0;i<mask.size();++i)
            if(mask[i]>.5f && m.delta[i][2]<0)m.delta[i][2]=0;
    }
    for(int s=0;s<2;s++)if(total[s])for(auto& c:center[s])c/=total[s];
    RigMorph shrink{"iris_001",{}},hide{"iris_002",{}};
    for(size_t i=0;i<mask.size();++i){
        auto& v=p.vertices[i];int s=v[0]>0;
        auto& c=center[s];
        float w=std::clamp(mask[i],0.f,1.f);
        shrink.delta.push_back({w*(-.386f*(v[0]-c[0])-.111f*c[0]),
            w*(-.379f*(v[1]-c[1])+.001035f),w*(-.432f*(v[2]-c[2])+.00154f)});
        hide.delta.push_back({0,0,-.02996f*w});
    }
    p.morphs.push_back(std::move(shrink));p.morphs.push_back(std::move(hide));
    return 2;
}

// Use only the original MLTD subtexture. Skin and blink deltas must be
// identical to the source eye. This thin layer never casts a shadow.
inline size_t AddEyeReflections(ExternalRig& rig){
    if(rig.profile=="UMA"){
        for(auto& p:rig.parts){
            if(p.meshName!="ExternalIris")continue;
            auto stem=p.texture.stem().string();
            if(!stem.ends_with("_eye0"))continue;
            auto path=p.texture.parent_path()/(stem.substr(0,stem.size()-1)+"hi.png");
            if(!std::filesystem::is_regular_file(path))continue;
            auto layer=p;
            layer.meshName="ExternalEyeReflection";layer.texture=path;
            // Source eye0 is a four-column, two-row atlas. The reflection
            // belongs to a single cell and follows the iris skin and shapes.
            for(size_t i=0;i<layer.uv.size();++i){
                auto& uv=layer.uv[i];
                uv[0]=std::clamp(4*uv[0],.001f,.999f);
                uv[1]=std::clamp(2*uv[1]-(layer.vertices[i][0]<0?1.f:0.f),.001f,.999f);
                layer.vertices[i][2]+=.00018f;
            }
            rig.parts.push_back(std::move(layer));
            return 1;
        }
        return 0;
    }
    if(rig.profile!="MLTD")return 0;
    std::vector<ExternalPart> layers;
    for(auto& p:rig.parts){
        if(FaceKey(p.meshName)!="eyes"||p.uv.size()!=p.vertices.size())continue;
        auto stem=p.texture.stem().string();
        bool left=stem.ends_with("_eyel");
        if(!left&&!stem.ends_with("_eyer"))continue;
        stem.back()='h';
        auto path=p.texture.parent_path()/(stem+".png");
        if(!std::filesystem::is_regular_file(path))continue;
        auto& layer=layers.emplace_back(p);
        layer.meshName="ExternalEyeReflection";layer.texture=path;
        // Inverse UV transform around the material's lens center. Approximate
        // the rest pose only. Do not invent camera offsets or a white dot.
        float angle=left?-.12f:.12f,co=std::cos(angle),si=std::sin(angle);
        for(size_t i=0;i<layer.uv.size();++i){
            auto& uv=layer.uv[i];
            float u=uv[0]-.5f-(left?-.05f:.05f),v=uv[1]-.5f;
            uv={.5f+(co*u+si*v)/1.2f,.5f+co*v-si*u};
            layer.vertices[i][2]+=.00015f;
        }
    }
    if(layers.size()!=2)return 0;
    if(layers[0].uv.empty()||layers[1].uv.empty()||
       layers[0].vertices.front()[0]*layers[1].vertices.front()[0]>=0)return 0;
    for(auto& l:layers)rig.parts.push_back(std::move(l));
    return 2;
}

// Transfer the reference's downward-facing jaw normal profile. Distances
// are relative to the actor's own chin and mouth, in bind space.
inline size_t FitJawNormals(const ExternalPart& p,std::vector<RigPoint>& normals){
    const RigMorph* mouth=nullptr;
    for(auto& m:p.morphs)if(FaceKey(m.name)=="mouth_024")mouth=&m;
    if(!mouth||mouth->delta.size()!=p.vertices.size())return 0;
    float lip=std::numeric_limits<float>::max(),front=0;
    for(size_t i=0;i<p.vertices.size();++i){
        auto& v=p.vertices[i];
        if(std::abs(v[0])<.014f&&std::abs(mouth->delta[i][1])>.002f){
            lip=std::min(lip,v[1]);front=std::max(front,v[2]);
        }
    }
    if(front<=0)return 0;
    float chin=lip;
    for(auto& v:p.vertices)if(std::abs(v[0])<.025f&&v[2]>front*.62f)chin=std::min(chin,v[1]);
    if(lip-chin<.006f||lip-chin>.065f)return 0;
    if(normals.empty())normals=p.normals;
    size_t count=0;
    for(size_t i=0;i<p.vertices.size();++i){
        auto& v=p.vertices[i];auto& n=normals[i];
        if(v[1]>=lip||v[2]<front*.55f||n[2]<.4f||n[1]<-.55f)continue;
        float t=std::clamp((lip-v[1])/(lip-chin),0.f,1.f);
        t*=std::clamp((.053f-std::abs(v[0]))/.03f,0.f,1.f);
        if(t<=0)continue;
        float y=n[1]+t*(std::min(n[1],-.49f)-n[1]);
        float scale=std::sqrt((1-y*y)/(n[0]*n[0]+n[2]*n[2]));
        n={n[0]*scale,y,n[2]*scale};++count;
    }
    return count;
}
// Coincident face and neck rims are split by material. Keep the source
// topology, UVs, blink deltas and skinning, but join the shading normals.
// Restrict this to the underside of the jaw, never the back of the scalp.
inline size_t JoinThroatRim(const ExternalRig& rig,const ExternalPart& neck,
                             std::vector<RigPoint>& out,std::vector<unsigned char>& rim){
    if(!neck.neckSurface||out.size()!=neck.vertices.size())return 0;
    std::map<RigPoint,RigPoint> candidates;
    for(auto& face:rig.parts){
        auto name=FaceKey(face.meshName);
        if(name!="face"&&name!="m_head"&&!(name=="m_face"&&rig.profile!="SCSP"))continue;
        for(size_t i=0;i<face.vertices.size();++i){
            auto n=face.normals[i];
            if(n[1]>-.55f||face.vertices[i][2]<0)continue;
            candidates.emplace(face.vertices[i],n);
        }
    }
    rim.assign(out.size(),0);
    size_t count=0;
    for(size_t i=0;i<out.size();++i){
        auto p=neck.vertices[i];
        if(p[2]<0)continue;
        constexpr float tol=.0001f;
        float best=tol*tol;
        for(auto it=candidates.lower_bound({p[0]-tol,-100.f,-100.f});
            it!=candidates.end()&&it->first[0]<=p[0]+tol;++it){
            float d=0;
            for(int j=0;j<3;++j){auto dx=p[j]-it->first[j];d+=dx*dx;}
            if(d>=best)continue;
            best=d;out[i]=it->second;rim[i]=1;
        }
        count+=rim[i];
    }
    return count;
}
// Derive the throat transition from this model's chin. No fixed world
// height, vertex displacement or light direction is involved.
inline float ChinLevel(const ExternalRig& rig){
    float y=std::numeric_limits<float>::max();
    for(auto& part:rig.parts){
        auto name=FaceKey(part.meshName);
        if(part.pmxSurface!=ExternalPart::PmxSurface::Face&&name!="face"&&name!="m_head"&&
           !(name=="m_face"&&rig.profile!="SCSP"))continue;
        if(std::none_of(part.morphs.begin(),part.morphs.end(),[](auto& m){return FaceKey(m.name)=="mouth_024";}))continue;
        for(auto& v:part.vertices)if(std::abs(v[0])<.023f&&v[2]>.043f)y=std::min(y,v[1]);
    }
    return y;
}
inline size_t FitThroat(const ExternalPart& part,float chin,float amount,std::vector<RigPoint>& out,bool nativeSlope=false){
    if(!part.neckSurface||amount<=0||chin==std::numeric_limits<float>::max())return 0;
    out=part.normals;
    size_t changed=0;
    for(size_t i=0;i<out.size();++i){
        auto& p=part.vertices[i];auto& n=out[i];
        if(nativeSlope){
            // Geo_Body centerline at chin -1 mm and +10 mm: Ny=-.162
            // and -.981. Lateral samples turn later and less steeply.
            // Keep the lower neck, collar, back and existing cap untouched.
            if(p[1]<chin-.009f||p[1]>chin+.04f||n[2]<=.08f||n[1]>.45f||n[1]<-.98f)continue;
            auto smooth=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3.f-2.f*x);};
            float side=std::clamp(std::abs(n[0])/.6f,0.f,1.f);
            float t=smooth((p[1]-chin+.001f-.004f*side)/.011f);
            float target=std::lerp(-.16f+.075f*side,-.98f+.15f*side,t);
            float blend=amount*smooth((p[1]-chin+.009f)/.008f)*smooth((n[2]-.08f)/.22f);
            if(blend<=0)continue;
            float y=std::lerp(n[1],target,blend);
            float k=std::sqrt((1-y*y)/(n[0]*n[0]+n[2]*n[2]));
            n={k*n[0],y,k*n[2]};++changed;
            continue;
        }
        if(n[2]<.15f||n[1]<-.84f||n[1]>.45f||p[1]>chin+.04f)continue;
        float a=std::clamp((p[1]-chin+.023f)/.037f,0.f,1.f);
        float blend=amount*std::clamp((n[2]-.15f)*2,0.f,1.f)*a*a*(3-2*a);
        if(blend<=0)continue;
        float y=std::lerp(n[1],std::min(n[1],-.84f),blend);
        float k=std::sqrt((1-y*y)/(n[0]*n[0]+n[2]*n[2]));
        n={k*n[0],y,k*n[2]};++changed;
    }
    return changed;
}
}
