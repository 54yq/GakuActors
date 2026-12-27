#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>

namespace GakuActors::CgssHead {
using Controls = std::map<size_t,std::vector<uint32_t>>;
inline const std::vector<RigPoint>* shape(const ExternalPart& p,const char* key){
    for(auto& m:p.morphs)if(m.name==key&&m.delta.size()==p.vertices.size())return &m.delta;
    return nullptr;
}
inline bool active(RigPoint d){
    return std::max({std::abs(d[0]),std::abs(d[1]),std::abs(d[2])})>.0002f;
}
inline RigPoint normalized(RigPoint p){
    float s=std::sqrt(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]);
    if(s>1.e-6f)for(auto& x:p)x/=s;
    return p;
}
// Only for the direct M_Head exporter. Recover a face island mistakenly
// flooded by a few hair anchors. Use original FBX control points, never
// coincident corners, so independent cards and hair retain their identity.
inline size_t recover(ExternalPart& face,ExternalPart& hair,const std::vector<uint32_t>& ids,
                      const std::vector<std::string>& bones){
    if(face.meshName!="M_Head"||hair.meshName!="ActorsHair"||
       !hair.authoredName.starts_with("ActorsHair_")||face.texture!=hair.texture||
       face.morphs.size()!=hair.morphs.size()||ids.size()!=hair.vertices.size()||ids.size()%3)
        return 0;
    for(size_t j=0;j<hair.morphs.size();j++)
        if(hair.morphs[j].name!=face.morphs[j].name)return 0;
    auto a=shape(hair,"SourcePose_A"),l=shape(hair,"eye_l_smile"),r=shape(hair,"eye_r_smile");
    if(!a||!l||!r||!std::any_of(a->begin(),a->end(),active))return 0;
    std::map<uint32_t,size_t> first;
    std::vector<size_t> parent(ids.size()/3);
    std::iota(parent.begin(),parent.end(),size_t{});
    auto find=[&](size_t i){
        while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}
        return i;
    };
    for(size_t i=0;i<ids.size();i++){
        auto j=first.try_emplace(ids[i],i).first->second;
        parent[find(i/3)]=find(j/3);
    }
    struct Votes{
        size_t n{},seed{},mouth{},left{},right{};
        bool skin()const{return mouth>=3&&left>=3&&right>=3&&seed*8<n;}
    };
    std::vector<Votes> votes(parent.size());
    for(auto [id,i]:first){
        auto& v=votes[find(i/3)];
        ++v.n;v.mouth+=active(a->at(i));v.left+=active(l->at(i));v.right+=active(r->at(i));
        auto& w=hair.skin.at(i);
        for(int j=0;j<4;j++)if(w.weight[j]>.1f){
            auto& b=bones.at(w.index[j]);
            if(b.find("Hair")!=std::string::npos||b.find("hair")!=std::string::npos){++v.seed;break;}
        }
    }
    size_t take=0;
    for(size_t i=0;i<parent.size();i++)take+=votes[find(i)].skin();
    if(!take||take==parent.size())return 0;
    // UFBX has expanded every face into independent triangle corners.
    // Preserve every stream and the ordering of the two existing slots.
    auto start=face.vertices.size();
    size_t kept=0;
    for(size_t i=0;i<ids.size();i++){
        if(votes[find(i/3)].skin()){
            face.triangles.push_back(int(face.vertices.size()));
            face.vertices.push_back(hair.vertices[i]);face.normals.push_back(hair.normals[i]);
            face.uv.push_back(hair.uv[i]);face.skin.push_back(hair.skin[i]);
            for(size_t j=0;j<hair.morphs.size();j++)face.morphs[j].delta.push_back(hair.morphs[j].delta[i]);
        }else{
            hair.vertices[kept]=hair.vertices[i];hair.normals[kept]=hair.normals[i];
            hair.uv[kept]=hair.uv[i];hair.skin[kept]=hair.skin[i];
            for(auto& m:hair.morphs)m.delta[kept]=m.delta[i];
            ++kept;
        }
    }
    hair.vertices.resize(kept);hair.normals.resize(kept);hair.skin.resize(kept);
    hair.uv.resize(kept);hair.triangles.resize(kept);
    for(auto& m:hair.morphs)m.delta.resize(kept);
    return face.vertices.size()-start;
}
// Match tools/ExternalModel/source_job.py's original skin-lighting blend
// for recovered corners only. UFBX has already transformed the source axes.
inline void restoreSkin(ExternalPart& face,size_t count){
    if(!count)return;
    auto a=shape(face,"SourcePose_A");if(!a)return;
    float front=0,orientation=0;
    for(size_t i=0;i<a->size();i++)if(active((*a)[i]))front+=face.vertices[i][2];
    if(std::abs(front)<.025f)return;
    const float side=front>0?1.f:-1.f;
    for(size_t i=0;i<a->size();i++)if(face.vertices[i][2]*side>.025f)orientation+=face.normals[i][2];
    if(std::abs(orientation)<.01f)return;
    const float nz=orientation>0?1.f:-1.f,sign=side*nz;
    for(size_t i=face.vertices.size()-count;i<face.vertices.size();++i){
        auto p=face.vertices[i];auto& n=face.normals[i];
        if(n[2]*nz<-.25f)continue;
        float f=.72f*std::clamp((side*p[2]-.005f)/.025f,0.f,1.f)*
            std::clamp((.085f-std::abs(p[0]))/.027f,0.f,1.f);
        auto dir=normalized({sign*p[0]*4.5f,n[1]*.12f,nz});
        for(int j=0;j<3;j++)n[j]+=f*(dir[j]-n[j]);
        n=normalized(n);
    }
}
// A switchable eye can use rigid EX_eye_* children instead of skinning
// directly to Eye_L/R. The visible pair shares the parents' bind origins;
// the alternate pair is parked behind the face. Normalize only complete,
// unambiguous rigid sheets before both gaze binding and UV classification.
inline size_t bindIrisChildren(ExternalRig& rig){
    if(rig.profile!="CGSS"||rig.origins.size()!=rig.bones.size()||
       rig.parents.size()!=rig.bones.size())return 0;
    int parent[2]{-1,-1},child[2]{-1,-1};
    std::string suffix;
    for(int s=0;s<2;++s){
        std::string key=s?"Eye_R":"Eye_L";
        for(int i=0;i<int(rig.bones.size());++i)if(rig.bones[i]==key){
            if(parent[s]>=0)return 0;
            parent[s]=i;
        }
        if(parent[s]<0)return 0;
        std::string prefix=s?"EX_eye_R_":"EX_eye_L_";
        for(int i=0;i<int(rig.bones.size());++i){
            auto& name=rig.bones[i];
            if(rig.parents[i]!=key||!name.starts_with(prefix)||name.size()==prefix.size())continue;
            const auto& a=rig.origins[parent[s]];
            const auto& b=rig.origins[i];
            if(std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2])>.00001f)continue;
            if(child[s]>=0||(!suffix.empty()&&suffix!=name.substr(prefix.size())))return 0;
            child[s]=i;
            suffix=name.substr(prefix.size());
        }
        if(child[s]<0)return 0;
    }
    std::vector<RigWeight*> sheet[2];
    for(auto& p:rig.parts)if(p.meshName=="M_Head"){
        if(p.triangles.size()%3||p.skin.size()!=p.vertices.size())return 0;
        for(size_t i=0;i<p.triangles.size();i+=3){
            int side=-1,count=0;
            for(int j=0;j<3;++j){
                auto v=p.triangles[i+j];
                auto& w=p.skin.at(v);
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    if(w.index[k]==parent[0]||w.index[k]==parent[1])return 0;
                    int s=w.index[k]==child[0]?0:w.index[k]==child[1]?1:-1;
                    if(s<0)continue;
                    if(k||w.weight[k]!=1.f||(side>=0&&side!=s)||
                       p.vertices.at(v)[0]*rig.origins[parent[s]][0]<=0)return 0;
                    side=s;
                    ++count;
                    sheet[s].push_back(&w);
                }
            }
            if(count&&count!=3)return 0;
        }
    }
    if(sheet[0].empty()||sheet[1].empty())return 0;
    for(int s=0;s<2;++s)for(auto w:sheet[s])w->index[0]=parent[s];
    return sheet[0].size()+sheet[1].size();
}
// The reflection field is packed from tx_chr..._spec, never from the
// accessory's separate _obj_spec atlas. A clip or rosette can borrow hair
// skin weights without sharing its UVs or shader. Preserve the atlas,
// topology, weights, and transforms and change only the surface route.
inline size_t separateProps(ExternalRig& rig){
    if(rig.profile!="CGSS")return 0;
    size_t count=0;
    for(auto& p:rig.parts){
        if(p.meshName!="ActorsHair"||!p.authoredName.starts_with("ActorsHair_"))continue;
        auto s=p.texture.stem().u8string();
        if(!s.starts_with(u8"tx_chr"))continue;
        const auto pos=s.rfind(u8"_obj_");
        if(pos==s.npos)continue;
        s.erase(pos,4);
        auto main=std::find_if(rig.parts.begin(),rig.parts.end(),[&](const auto& q){
            return q.meshName=="ActorsHair"&&q.texture.parent_path()==p.texture.parent_path()&&
                   q.texture.stem().u8string()==s;
        });
        if(main==rig.parts.end())continue;
        p.meshName="ActorsHeadProp";
        ++count;
    }
    return count;
}
inline size_t repair(ExternalRig& rig,const Controls& controls){
    size_t result=0;
    if(rig.profile!="CGSS")return 0;
    bindIrisChildren(rig);
    separateProps(rig);
    for(auto& [j,ids]:controls)if(j>0&&j<rig.parts.size()){
        auto& face=rig.parts[j-1];
        size_t count=recover(face,rig.parts[j],ids,rig.bones);
        restoreSkin(face,count);result+=count;
    }
    return result;
}
// Some position-only eye shapes move alternate sheets from behind the
// skull onto the lid. Keep the fitted winding and UVs. Use the same
// forward lighting field as the central skin at the displayed location.
// Call after fitting because FBX winding is inferred from bind normals.
inline size_t lightEyeSheets(ExternalRig& rig){
    if(rig.profile!="CGSS")return 0;
    size_t changed=0;
    for(auto& face:rig.parts){
        if(face.meshName!="M_Head"||face.normals.size()!=face.vertices.size()||
           !shape(face,"SourcePose_A"))continue;
        for(auto key:{"eye_l_smile","eye_r_smile","eye_l_close","eye_r_close"}){
            auto delta=shape(face,key);if(!delta)continue;
            for(size_t i=0;i<delta->size();i++){
                auto& n=face.normals[i];auto p=face.vertices[i];auto d=(*delta)[i];
                if(n[2]>=0||p[2]>=-.025f||d[2]<=.08f||p[2]+d[2]<=.025f)continue;
                n=normalized({(p[0]+d[0])*4.5f,-.04f,1.f});
                ++changed;
            }
        }
    }
    return changed;
}
}
