#pragma once
#include "ExternalLiveFace.hpp"
#include "NeckFit.hpp"

namespace GakuActors::SurfaceFit {
// External meshes have no mapping to the carrier costume's RampAdd rows.
// Use the logical body role even if a cutout borrows a hair shader.
inline constexpr bool isolateCostumeRamp(std::string_view role,bool translucent){
    return !translucent&&(role=="m_bdy"||role=="m_bdyco");
}

// Alpha is often packed data. Require both a material/mesh semantic and
// sustained fractional coverage. Cutout edges alone do not qualify.
inline bool blendHint(const ExternalPart& part){
    auto stem=part.texture.stem().u8string();
    for(auto key:{part.meshName,part.authoredName,std::string(stem.begin(),stem.end())}){
        for(auto& c:key)c=char(std::tolower(static_cast<unsigned char>(c)));
        for(auto token:{"lens","glass","translucent","transparent","sheer","veil","chiffon","alphablend","alpha_blend","レンズ","ガラス","半透明"})
            if(key.find(token)!=std::string::npos)return true;
        if(key=="alpha"||key.starts_with("alpha_")||key.ends_with("_alpha"))return true;
    }
    return false;
}
inline bool softAlpha(const unsigned char* pixels,size_t count){
    size_t fractional=0,visible=0;
    for(size_t i=0;i<count;++i){
        auto a=pixels[4*i+3];
        visible+=a>=8;
        fractional+=a>=8&&a<=247;
    }
    return visible&&fractional*4>=visible;
}

// rig.z is a source-to-target reflection, not the fitted actor's forward axis.
inline float browForward(const TargetRig& target){
    return NeckFit::pivot(target.at("LeftToeBase").bind)[2]>
           NeckFit::pivot(target.at("LeftFoot").bind)[2]?1.f:-1.f;
}
struct BrowTriangle {
    RigPoint a,b,c;
    float det;
    float depth(RigPoint p,float forward)const{
        for(int i=0;i<3;i++)p[i]-=a[i];
        float u=(p[0]*c[1]-p[1]*c[0])/det,v=(b[0]*p[1]-b[1]*p[0])/det;
        if(u<0||v<0||u+v>1)return 0;
        return forward*(u*b[2]+v*c[2]-p[2]);
    }
};

// Sample the already fitted ribbon. Unity adds deltas, but the forehead
// surface is nonlinear, so individual shape offsets need not add up.
struct BrowMix {
    static constexpr float range=.004f;
    struct Channel {std::string name;std::vector<RigPoint> delta;float weight{};};
    std::vector<Channel> channels;
    std::vector<RigPoint> points;
    std::vector<BrowTriangle> tris;
    std::array<std::vector<unsigned>,32> bins;
    float start{},scale{},forward{},offset{};
    bool sampled{};
    int bin(float x)const{return int(std::clamp((x-start)*scale,0.f,31.f));}
    float update(const std::map<std::string,float>& values){
        bool changed=!sampled;
        for(auto& ch:channels){
            auto it=values.find(ch.name);
            float w=it==values.end()?0.f:it->second;
            if(std::abs(ch.weight-w)>=.01f){ch.weight=w;changed=true;}
        }
        if(!changed)return offset;
        sampled=true;
        offset=0;
        for(size_t i=0;i<points.size();i++){
            auto p=points[i];
            for(auto& ch:channels)if(ch.weight>0)
                for(int k=0;k<3;k++)p[k]+=ch.delta[i][k]*(ch.weight*.01f);
            for(unsigned j:bins[bin(p[0])]){
                float depth=tris[j].depth(p,forward);
                offset=std::max(offset,depth-.00010f);
            }
        }
        return offset=std::min(offset,range);
    }
};

// SCSP brows are solid ribbons. A face can cover the outward ridge when
// lowering a brow. Measure each pose against the fitted face, keeping the
// entire ribbon rigid in depth and leaving its X/Y motion and skin intact.
inline float browClearance(ExternalPart& brow,const ExternalPart& face,float forward,BrowMix* mix=nullptr){
    if(brow.vertices.empty()||brow.vertices.size()>4096||face.triangles.size()>300000)return 0;
    std::vector<BrowTriangle> tris;
    auto cross=[](RigPoint a,RigPoint b){return a[0]*b[1]-b[0]*a[1];};
    auto sub=[](RigPoint a,RigPoint b){for(int i=0;i<3;i++)a[i]-=b[i];return a;};
    auto lo=brow.vertices.front(),hi=lo;
    for(auto p:brow.vertices)for(int i=0;i<2;i++){lo[i]=std::min(lo[i],p[i]);hi[i]=std::max(hi[i],p[i]);}
    for(size_t i=0;i+2<face.triangles.size();i+=3){
        auto a=face.vertices.at(face.triangles[i]),b=face.vertices.at(face.triangles[i+1]),c=face.vertices.at(face.triangles[i+2]);
        bool overlaps=true;
        for(int k=0;k<2;k++)if(std::max({a[k],b[k],c[k]})<lo[k]-.025f||std::min({a[k],b[k],c[k]})>hi[k]+.025f)overlaps=false;
        if(!overlaps)continue;
        b=sub(b,a);c=sub(c,a);
        float det=cross(b,c);
        if(std::abs(det)>1e-11f)tris.push_back({a,b,c,det});
    }
    if(tris.empty()||tris.size()*brow.vertices.size()>2000000)return 0;
    auto lift=[&](const RigMorph* pose,float weight){
        float deepest=0;
        for(size_t i=0;i<brow.vertices.size();++i){
            auto p=brow.vertices[i];
            if(pose)for(int k=0;k<3;k++)p[k]+=weight*pose->delta.at(i)[k];
            for(auto& t:tris){
                float depth=t.depth(p,forward);
                if(depth<.004f)deepest=std::max(deepest,depth);
            }
        }
        // Leave the back wall embedded. Only expose the visible stroke.
        return std::clamp(deepest-.00010f,0.f,.002f);
    };
    float rest=lift(nullptr,0),peak=rest;
    // The forehead curves between the authored endpoints. A linear blend
    // needs clearance at half weight as well, without adding a new channel.
    std::vector<std::pair<RigMorph*,float>> poses;
    float extra=0;
    for(auto& m:brow.morphs)if(FaceKey(m.name).starts_with("brow_")&&m.delta.size()==brow.vertices.size()){
        if(poses.size()>=32)return 0;
        float moved=lift(&m,1);
        extra=std::max(extra,lift(&m,.5f)-.5f*(rest+moved));
        poses.emplace_back(&m,moved);
    }
    rest=std::min(.002f,rest+extra);
    peak=rest;
    for(auto [pose,depth]:poses){
        float moved=std::min(.002f,depth+extra);
        peak=std::max(peak,moved);
        for(auto& d:pose->delta)d[2]+=forward*(moved-rest);
    }
    for(auto& p:brow.vertices)p[2]+=forward*rest;
    if(mix&&!poses.empty()){
        mix->forward=forward;
        mix->start=lo[0]-.025f;
        mix->scale=32.f/(hi[0]-lo[0]+.05f);
        mix->points=brow.vertices;
        for(auto& pose:poses)mix->channels.push_back({FaceKey(pose.first->name),pose.first->delta});
        mix->tris=std::move(tris);
        for(unsigned i=0;i<mix->tris.size();i++){
            auto& t=mix->tris[i];
            int a=mix->bin(t.a[0]),b=mix->bin(t.a[0]+t.b[0]),c=mix->bin(t.a[0]+t.c[0]);
            for(int j=std::min({a,b,c});j<=std::max({a,b,c});j++)mix->bins[j].push_back(i);
        }
    }
    return peak;
}
}
