#pragma once
#include "ExternalLiveFace.hpp"
#include "ExternalEyeHighlight.hpp"
#include "ExternalSekaiSurface.hpp"

namespace GakuActors::SekaiFace {
inline bool sheet(const ExternalPart& p){
    return EyeHighlight::classify("SEKAI",p.authoredName)!=EyeHighlight::Layer::None;
}
inline bool internal(const std::string& name){
    return name.starts_with("ga_sekai_");
}
// The outer lip shares inward-pointing shading normals with the inner
// mouth. Aligning each triangle to its vertex normals can turn every
// other triangle of the lower lip inside out. Restore only isolated
// reversals corroborated by two adjacent faces on the same UV island.
inline size_t repairLipWinding(ExternalRig& rig){
    if(rig.profile!="SEKAI")return 0;
    size_t fixed=0;
    for(auto& p:rig.parts){
        if(FaceKey(p.meshName)!="face"||sheet(p)||p.triangles.empty()||
           p.triangles.size()%3||p.uv.size()!=p.vertices.size())continue;
        auto open=std::find_if(p.morphs.begin(),p.morphs.end(),[&](const RigMorph& m){
            const auto name=FaceKey(m.name);
            return (name=="mouth_a"||name=="mouth_024")&&m.delta.size()==p.vertices.size();
        });
        if(open==p.morphs.end())continue;
        using Point=std::pair<RigPoint,std::array<float,2>>;
        using Edge=std::pair<Point,Point>;
        auto point=[&](int i)->Point{return {p.vertices[i],p.uv[i]};};
        auto edge=[&](size_t i,int k)->Edge{
            return {point(p.triangles[i+k]),point(p.triangles[i+(k+1)%3])};
        };
        std::map<Edge,RigPoint> front;
        std::vector<std::pair<size_t,RigPoint>> back;
        for(size_t i=0;i<p.triangles.size();i+=3){
            const int a=p.triangles[i],b=p.triangles[i+1],c=p.triangles[i+2];
            // Authored A opens the lower lip downwards. Reject stationary
            // geometry, tiny export drift and the upper lip.
            auto lower=[&](int j){return size_t(j)<p.vertices.size()&&open->delta[j][1]<-.0001f;};
            if(!lower(a)||!lower(b)||!lower(c))continue;
            auto u=p.vertices[b],v=p.vertices[c];
            for(int k=0;k<3;++k){u[k]-=p.vertices[a][k];v[k]-=p.vertices[a][k];}
            RigPoint n{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
            float length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
            if(!(length>1e-10f))continue;
            for(auto& x:n)x/=length;
            if(n[2]<-.5f)back.emplace_back(i,n);
            if(n[2]>.5f)for(int k=0;k<3;++k){
                auto [it,unique]=front.emplace(edge(i,k),n);
                if(!unique)it->second={}; // ambiguous edge
            }
        }
        for(const auto& [i,n]:back){
            int votes=0;
            for(int k=0;k<3;++k){
                // Consistent neighbours traverse their common edge in
                // opposite directions. Same direction means a reversal.
                auto it=front.find(edge(i,k));
                if(it==front.end())continue;
                const auto& v=it->second;
                if(n[0]*v[0]+n[1]*v[1]+n[2]*v[2]<-.8f)++votes;
            }
            if(votes>=2){
                std::swap(p.triangles[i+1],p.triangles[i+2]);
                ++fixed;
            }
        }
    }
    return fixed;
}
// A SEKAI eye has its own signed, curved left/right/up/down shapes on both
// the iris and the highlight. Measure the combined two-eye motion once on
// the fitted iris. Do not slide UVs across the two islands of the atlas.
struct Look {
    using UV=std::array<float,2>;
    static constexpr const char* keys[]{"look_left","look_right","look_down","look_up"};
    RigPoint center[2]{};
    std::array<float,4> basis{},weight{};
    bool active{},tracking{};
    size_t samples{};
    bool fit(const ExternalRig& rig){
        if(rig.profile!="SEKAI")return false;
        center[0]=center[1]={};
        basis={};
        const ExternalPart* iris=nullptr;
        for(auto& p:rig.parts)if(EyeHighlight::classify(rig.profile,p.authoredName)==EyeHighlight::Layer::Iris){
            if(iris)return false;
            iris=&p;
        }
        if(!iris||iris->vertices.empty())return false;
        std::array<int,2> count{};
        for(auto& v:iris->vertices){
            int side=v[0]>0;
            ++count[side];
            for(int k=0;k<3;++k)center[side][k]+=v[k];
        }
        for(int i=0;i<2;++i){
            if(!count[i])return false;
            for(float& x:center[i])x/=count[i];
        }
        for(auto& m:iris->morphs){
            auto name=FaceKey(m.name);
            if(internal(name))name.erase(0,9);
            for(int i=0;i<4;++i)if(name==keys[i]&&m.delta.size()==iris->vertices.size()){
                double mean=0;
                for(auto p:m.delta)mean+=p[i/2];
                basis[i]=float(mean/m.delta.size());
            }
        }
        for(int i=0;i<4;++i)if(!(std::abs(basis[i])>.0001f&&std::abs(basis[i])<.05f))return false;
        return basis[0]*basis[1]<0&&basis[2]*basis[3]<0;
    }
    void drive(UV left,UV right,float gain){
        weight={};
        float sum=0;
        for(int i=0;i<4;++i){
            float delta=(left[i/2]+right[i/2])*.5f;
            if(!std::isfinite(delta)||std::abs(delta)>.05f||basis[i]==0){
                weight={};return;
            }
            weight[i]=std::max(0.f,delta*gain/basis[i]);
            sum+=weight[i];
        }
        for(float& v:weight)v*=100.f/std::max(1.f,sum);
        ++samples;
    }

    void publish(std::map<std::string,float>& values)const{
        auto read=[&](const char* key){auto it=values.find(key);return it==values.end()?0.f:it->second;};
        // Called after LimitFaceGroups. Blink + smile share one budget;
        // each wink can spend only the remaining closure on its own side.
        const float both=read("eye_001")+read("eye_003");
        float visible=1;
        for(int i=0;i<2;++i){
            const float amount=std::clamp(both+read(i?"eye_004":"eye_005")+read(i?"eye_011":"eye_012"),0.f,100.f);
            float t=std::clamp((amount-80.f)/20.f,0.f,1.f);
            const float hide=t*t*(3.f-2.f*t);
            values[i?"ga_sekai_lid_r":"ga_sekai_lid_l"]=amount*(1-hide);
            values[i?"ga_sekai_hide_r":"ga_sekai_hide_l"]=100.f*hide;
            visible=std::min(visible,1.f-hide);
        }
        // The look and pupil tracks affect both eyes in one shape. Cancel
        // them on full closure, so even an extreme gaze leaves zero area.
        if(auto it=values.find("iris_001");it!=values.end())it->second*=visible;
        if(tracking)for(int i=0;i<4;++i)values[std::string("ga_sekai_")+keys[i]]=weight[i]*visible;
    }
};

// A closed mouth is a real source sample. Preserve the source's signed
// contraction and corner shapes where present, without opening the seam
// or extrapolating beyond the artist's range. Never synthesize motion on
// a mesh which did not supply the corresponding mouth anchors.
inline size_t closedVisemes(ExternalPart& p,const std::set<std::string>& names){
    for(int n:{24,25,21,27,23})if(!names.contains(NumberedRole("mouth",n)))return 0;
    auto find=[&](const char* key)->const std::vector<RigPoint>*{
        for(auto& m:p.morphs)if(FaceKey(m.name)==key&&m.delta.size()==p.vertices.size())return &m.delta;
        return nullptr;
    };
    const auto thin=find("mouth_thin"),wide=find("mouth_spread");
    const auto smile=find("mouth_happy"),sad=find("mouth_sad");
    std::vector<RigMorph> added;
    for(int n=1;n<=33;++n){
        const auto& spec=native_lips::lips[n];
        if(spec.gap>0||(!spec.width&&!spec.corner))continue;
        auto name=NumberedRole("mouth",n);
        if(names.contains(name))continue;
        const auto width=spec.width<0?thin:spec.width>0?wide:nullptr;
        const auto corner=spec.corner<0?sad:spec.corner>0?smile:nullptr;
        if(!width&&!corner)continue;
        RigMorph shape{name,std::vector<RigPoint>(p.vertices.size())};
        const float horizontal=std::min(1.f,std::abs(spec.width/native_lips::lips[14].width));
        const float vertical=std::min(1.f,std::abs(spec.corner/native_lips::lips[2].corner));
        bool active=false;
        for(size_t i=0;i<p.vertices.size();++i){
            auto& v=shape.delta[i];
            const float x=p.vertices[i][0];
            if(width&&x*(*width)[i][0]*spec.width>0){
                v[0]=horizontal*(*width)[i][0];
                v[2]=horizontal*(*width)[i][2];
            }
            // The central +/-5 mm pair is where LipTransition measures
            // opening. The original happy/sad shapes can part those lips.
            if(corner){
                float u=std::clamp((std::abs(x)-.005f)/.009f,0.f,1.f);
                v[1]=vertical*u*u*(3.f-2.f*u)*(*corner)[i][1];
            }
            active|=std::abs(v[0])+std::abs(v[1])+std::abs(v[2])>1e-6f;
        }
        if(active)added.push_back(std::move(shape));
    }
    for(auto& m:added)p.morphs.push_back(std::move(m));
    return added.size();
}

// Native A/I/U/E/O roles feed the existing measured viseme mixer. Keep
// source data on the face and lashes. eye_happy is an open eye; nagomi
// closes the lid with a smile. Source L/R is fitted X negative/positive.
inline size_t adapt(ExternalRig& rig){
    if(rig.profile!="SEKAI")return 0;
    static const std::map<std::string,std::string> semantics{
        {"mouth_a","mouth_024"},{"mouth_i","mouth_025"},{"mouth_u","mouth_021"},
        {"mouth_e","mouth_027"},{"mouth_o","mouth_023"},
        {"eye_close","eye_001"},{"eye_nagomi","eye_003"},
        {"eye_wink_l","eye_005"},{"eye_wink_r","eye_004"},
        {"eye_close_l","eye_012"},{"eye_close_r","eye_011"},
        {"eyeblow_up","brow_013"},{"eyeblow_dw","brow_014"}
    };
    size_t changed=0;
    bool lids=false;
    for(auto& p:rig.parts)if(FaceKey(p.meshName)=="face"&&!sheet(p)){
        std::set<std::string> names;
        for(auto& m:p.morphs)names.insert(FaceKey(m.name));
        for(auto& m:p.morphs){
            auto it=semantics.find(FaceKey(m.name));
            if(it==semantics.end()||names.contains(it->second)||m.delta.size()!=p.vertices.size())continue;
            // Some exports repeat the same tiny nonzero field across
            // unrelated mouth and eyelid keys on a split eyebrow mesh.
            // Preserve small independent motions and ignore only shared drift.
            auto moves=[&](float limit){
                return std::any_of(m.delta.begin(),m.delta.end(),[&](auto v){
                    return std::max({std::abs(v[0]),std::abs(v[1]),std::abs(v[2])})>limit;
                });
            };
            if(!moves(1e-6f))continue;
            const auto& dst=it->second;
            if(!moves(.0001f)&&std::any_of(p.morphs.begin(),p.morphs.end(),[&](const auto& other){
                auto key=FaceKey(other.name);
                return ((dst.starts_with("mouth_")&&key.starts_with("eye_"))||
                        (dst.starts_with("eye_")&&key.starts_with("mouth_")))&&other.delta==m.delta;
            }))continue;
            names.insert(it->second);
            m.name=it->second;
            lids|=m.name=="eye_001"||m.name=="eye_003";
            ++changed;
        }
        changed+=closedVisemes(p,names);
    }
    if(!lids)return changed;
    for(auto& p:rig.parts)if(sheet(p)){
        for(auto& m:p.morphs){
            auto key=FaceKey(m.name);
            if(key=="eye_close_l"||key=="eye_close_r")m.name=key=="eye_close_l"?"ga_sekai_lid_l":"ga_sekai_lid_r";
            else if(key=="eye_scale")m.name="iris_001";
            else if(std::find(std::begin(Look::keys),std::end(Look::keys),key)!=std::end(Look::keys))
                m.name="ga_sekai_"+key;
            else continue;
            ++changed;
        }
        // All face sections are drawn independently and have no native
        // sclera stencil writer. Collapse just the closed eye's two sheets
        // under the lid at the end of the blink, leaving the other eye intact.
        for(int side=0;side<2;++side){
            RigPoint center{};
            size_t count=0;
            for(auto v:p.vertices)if((v[0]>0)==side){
                for(int j=0;j<3;++j)center[j]+=v[j];
                ++count;
            }
            if(!count)continue;
            for(auto& x:center)x/=float(count);
            auto& shape=p.morphs.emplace_back();
            shape.name=side?"ga_sekai_hide_r":"ga_sekai_hide_l";
            shape.delta.resize(p.vertices.size());
            for(size_t i=0;i<p.vertices.size();++i)if((p.vertices[i][0]>0)==side)
                for(int j=0;j<3;++j)shape.delta[i][j]=center[j]-p.vertices[i][j];
            ++changed;
        }
    }
    return changed;
}
}
