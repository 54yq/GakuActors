#pragma once
#include "ExternalFbx.hpp"
#include "GripChannels.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors::FingerFit {
// A skin/dress boundary can have different authored weights even at the
// same point. Capture it before joint offsets, while independent jewellery
// and close but separate surfaces can still be distinguished in source space.
struct ScspHandSeam {size_t body,skin,layer,corner;};
inline std::vector<ScspHandSeam> scspHandSeams(const ExternalRig& rig){
    std::vector<ScspHandSeam> seams;
    if(rig.profile!="SCSP")return seams;
    struct Anchor {size_t part,vertex;int joint;};
    std::map<std::array<int,3>,std::vector<Anchor>> anchors;
    for(bool layer:{false,true})for(size_t pi=0;pi<rig.parts.size();++pi){
        auto& part=rig.parts[pi];
        if(part.attachment!=ExternalPart::Attachment::None||part.meshName!=(layer?"dress":"bodyskin")||
           part.vertices.size()!=part.skin.size())continue;
        for(size_t j=0;j<part.skin.size();++j){
            auto& w=part.skin[j];
            auto slot=std::max_element(w.weight,w.weight+4)-w.weight;
            int id=w.index[slot];
            if(w.weight[slot]<=0||id<0||size_t(id)>=rig.bones.size())continue;
            const auto& name=rig.bones[id];
            if(!(name.starts_with("LeftHand")||name.starts_with("RightHand"))||
               name.back()<'1'||name.back()>'3')continue;
            auto p=part.vertices[j];
            // Match the fitter's cut groups, then require agreement to a
            // micron. Quantisation by itself can merge two thin layers.
            std::array<int,3> key{};
            for(int c=0;c<3;c++)key[c]=int(std::round(p[c]*10000));
            if(!layer){
                anchors[key].push_back({pi,j,id});
                continue;
            }
            auto it=anchors.find(key);
            if(it==anchors.end())continue;
            for(auto [body,skin,joint]:it->second){
                // FBX allocates distinct clusters per renderer, even for the
                // same joint. The fitted skin check below confirms the target.
                if(rig.bones[joint]!=name)continue;
                auto q=rig.parts[body].vertices[skin];
                if(std::hypot(p[0]-q[0],p[1]-q[1],p[2]-q[2])>.000001f)continue;
                seams.push_back({body,skin,pi,j});
                break;
            }
        }
    }
    return seams;
}

// Keep the original pad fit and the artist's UVs, normals, and unrelated
// shapes. Equal bind positions alone can split again as grip channels mix.
inline void matchScspHandSeams(ExternalRig& rig,const std::vector<ScspHandSeam>& seams,bool beforeFit=false){
    if(rig.profile!="SCSP")return;
    for(auto [body,skin,layer,corner]:seams){
        const auto& source=rig.parts.at(body);
        auto& dest=rig.parts.at(layer);
        auto& a=source.skin.at(skin);
        auto& b=dest.skin.at(corner);
        bool same=true;
        for(int i=0;i<4;++i)
            if(a.weight[i]!=b.weight[i]||(a.weight[i]>0&&a.index[i]!=b.index[i]))same=false;
        if(!same)continue; // Only the arm fitter's reconciled cuts.
        if(beforeFit){
            dest.vertices.at(corner)=source.vertices.at(skin);
            continue;
        }
        std::array<RigPoint,GripChannels::count> offsets{};
        std::array<size_t,GripChannels::count> slots{};
        slots.fill(dest.morphs.size());
        auto read=[&](const ExternalPart& part,bool fromSkin){
            std::array<bool,GripChannels::count> seen{};
            for(size_t i=0;i<part.morphs.size();++i){
                const auto& m=part.morphs[i];
                if(!m.name.starts_with("__GA_"))continue;
                for(int n=0;n<GripChannels::count;++n)if(m.name==GripChannels::names[n]){
                    if(seen[n]||m.delta.size()!=part.vertices.size())return false;
                    seen[n]=true;
                    if(fromSkin)offsets[n]=m.delta[skin];
                    else slots[n]=i;
                }
            }
            return true;
        };
        if(!read(source,true)||!read(dest,false))continue;
        dest.vertices.at(corner)=source.vertices.at(skin);
        auto missing=dest.morphs.size();
        for(int n=0;n<GripChannels::count;++n){
            auto index=slots[n];
            if(index==missing){
                if(offsets[n]==RigPoint{})continue;
                index=dest.morphs.size();
                dest.morphs.push_back({GripChannels::names[n],std::vector<RigPoint>(dest.vertices.size())});
            }
            dest.morphs[index].delta[corner]=offsets[n];
        }
    }
}

// In SCSP the rails end at the last joint. A longer free pad then reaches
// through the palm on the native closed fist. Fit once in bone-local space.
// Lengths and half thicknesses in metres from the carrier's bare Geo_Body.
// Preserve the pointing/contact reach of the index and middle fingers.
inline void fitScspPads(ExternalRig& rig,const RigPlan& plan){
    if(rig.profile!="SCSP"||plan.targets.size()!=plan.bones.size())return;
    struct Reference {const char* digit;float span,length,radius;bool shorten;};
    constexpr Reference measured[]={
        {"Pinky",.01136f,.015f,.0043f,true},{"Ring",.01670f,.017f,.0056f,true},
        {"Middle",.01676f,.018f,.0060f,false},{"Index",.01431f,.0166f,.0049f,false},
        {"Thumb",.02575f,.022f,.0062f,true}};
    for(auto& part:rig.parts){
        if(part.attachment!=ExternalPart::Attachment::None||part.meshName!="bodyskin"||
           part.vertices.size()!=part.skin.size())continue;
        for(std::string hand:{"LeftHand","RightHand"})for(auto ref:measured){
            // Reuse the existing per-hand base shape. At full grip restore
            // its original XYZ endpoint before the tip limiter is applied.
            auto grip=std::find_if(part.morphs.begin(),part.morphs.end(),[&](const auto& m){
                return m.name==GripChannels::names[hand=="RightHand"];
            });
            if(grip==part.morphs.end()||grip->delta.size()!=part.vertices.size())continue;
            const std::string base=hand+ref.digit;
            int ids[3]{};
            for(int j=0;j<3;j++){
                auto it=std::find(plan.targets.begin(),plan.targets.end(),base+char('1'+j));
                ids[j]=it==plan.targets.end()?-1:int(it-plan.targets.begin());
            }
            if(*std::min_element(ids,ids+3)<0)continue;
            const auto& b=plan.bones[ids[2]].bind;
            float sign=hand=="LeftHand"?-1.f:1.f;
            auto local=[&](const RigPoint& p){
                RigPoint v{};
                for(int c=0;c<3;c++)v[c]=sign*(b[c]*p[0]+b[c+4]*p[1]+b[c+8]*p[2]+b[c+12]);
                return v;
            };
            // A rigid bind is required for both the pivot and inverse delta.
            bool rigid=true;
            for(int id:ids){
                const auto& m=plan.bones[id].bind;
                for(int a=0;a<3;a++)for(int c=0;c<=a;c++){
                    float dot=0;for(int k=0;k<3;k++)dot+=m[4*a+k]*m[4*c+k];
                    if(!(std::abs(dot-float(a==c))<.001f))rigid=false;
                }
            }
            if(!rigid)continue;
            auto pivot=[&](int id){
                const auto& m=plan.bones[id].bind;
                RigPoint p{};
                for(int c=0;c<3;c++)for(int d=0;d<3;d++)p[c]-=m[4*c+d]*m[12+d];
                return local(p);
            };
            auto mid=pivot(ids[1]),root=pivot(ids[0]);
            float scale=-mid[0]/ref.span;
            if(!(scale>.85f&&scale<1.15f&&mid[0]-root[0]>.012f&&
                 std::abs(mid[1])<.002f&&std::abs(mid[2])<.002f))continue;
            bool thumb=base.ends_with("Thumb");
            float length=0,lo=1,hi=-1;
            int count=0;
            for(size_t j=0;j<part.skin.size();j++){
                int k=part.skin[j].index[0];
                if(k!=ids[1]&&k!=ids[2])continue;
                auto v=local(part.vertices[j]);
                if(k==ids[2]){length=std::max(length,v[0]);++count;}
                if(k==ids[thumb?2:1]){lo=std::min(lo,v[1]);hi=std::max(hi,v[1]);}
            }
            float target=ref.length*scale,diameter=hi-lo;
            if(count<48||!(length>target*(thumb?1.025f:1.10f)&&length<target*1.55f&&
                           diameter>.006f&&diameter<.019f))continue;
            float excess=std::max(0.f,diameter-2*ref.radius*scale);
            float narrow=std::clamp(excess/diameter,0.f,.15f);
            float shorten=ref.shorten?std::min(length-target,length*.32f):0.f;
            // The middle finger can protrude through the curved thumb.
            // Centre its second section on the measured native offset and
            // fade out before the nail. Leave the index pinch axis alone.
            bool middle=base.ends_with("Middle");
            float correction=middle?std::clamp(.0029f*scale-(hi+lo)*.5f,0.f,.0044f*scale):0.f;
            for(size_t j=0;j<part.skin.size();j++){
                int k=part.skin[j].index[0];
                if(k!=ids[0]&&k!=ids[1]&&k!=ids[2])continue;
                auto& p=part.vertices[j];
                auto v=local(p);
                float reach=std::clamp(v[0]/(middle?target:length),0.f,1.f);
                // Leave the web fixed. The thumb crosses the hand obliquely.
                float t=thumb?.5f+v[0]/(.020f*scale):1.f+(v[0]-mid[0])/(.30f*(mid[0]-root[0]));
                float blend=std::clamp(1.f+(v[0]-mid[0])/(.50f*(mid[0]-root[0])),0.f,1.f);
                if(t<=0&&!(correction>0&&blend>0))continue;
                t=std::clamp(t,0.f,1.f);t=t*t*(3-2*t);
                if(!ref.shorten)t*=1-reach;
                float pad=thumb?std::min(.002f*scale,excess):.0006f*reach*(shorten>0);
                RigPoint delta{-shorten*reach,-t*(narrow*v[1]+pad),-t*narrow*(2.f/3)*v[2]};
                delta[1]+=correction*blend*blend*(3-2*blend)*(1-reach);
                for(int c=0;c<3;c++){
                    float original=p[c];
                    for(int d=0;d<3;d++)p[c]+=sign*b[4*c+d]*delta[d];
                    if(p[c]!=original)grip->delta[j][c]=(original+grip->delta[j][c])-p[c];
                }
            }
        }
    }
}
}
