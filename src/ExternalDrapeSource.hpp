#pragma once
#include "ExternalStreamer.hpp"
#include <cctype>
#include <cmath>
#include <algorithm>
namespace GakuActors {
// Preserve the branch before remapping. Independent surfaces such as the
// transparent lace and the fabric often share no vertices, only a root.
struct ExternalDrapeSource {
    using Marks=RigDrapes;
    std::vector<std::pair<size_t,size_t>> hem;
    struct Link {size_t part,corner,branch;float weight;};
    std::vector<Link> links;
    std::set<size_t> overlays;
    static std::string lower(std::string key){
        for(auto& c:key)c=char(std::tolower(static_cast<unsigned char>(c)));
        return key;
    }
    static bool waist(const std::string& key){
        return key=="hips"||key=="hip"||key=="pelvis"||key=="waist";
    }
    explicit ExternalDrapeSource(const ExternalRig& rig){
        if(rig.profile=="PMX"||rig.bones.size()!=rig.parents.size())return;
        std::map<std::string,size_t> index;
        for(size_t i=0;i<rig.bones.size();++i)index.try_emplace(rig.bones[i],i);
        // Preserve low-weight seam corners separately. They can bridge
        // the driven panels to the rigid waist without themselves taking
        // part in leg collisions.
        std::vector<bool> edge;
        for(auto& n:rig.bones){
            auto label=lower(n);
            edge.push_back(ExternalPanelName(label,true));
        }
        // Untethered skirt bows in older exports can still identify a
        // unique support panel through their shared source weights.
        auto skirtBow=[](const std::string& name){
            return name.find("skirt")!=name.npos&&name.find("ribbon")!=name.npos;
        };
        std::map<size_t,size_t> parents;
        for(size_t i=0;i<edge.size();++i)if(edge[i]&&skirtBow(lower(rig.bones[i]))){
            auto p=index.find(rig.parents[i]);
            if(p!=index.end()&&edge[p->second]&&!skirtBow(lower(rig.bones[p->second])))
                parents[i]=p->second;
            else if(rig.parents[i].empty())parents[i]=SIZE_MAX;
        }
        if(std::any_of(parents.begin(),parents.end(),[](auto p){return p.second==SIZE_MAX;})){
            std::map<size_t,std::set<size_t>> support;
            for(auto& part:rig.parts)for(auto& w:part.skin)for(int j=0;j<4;++j)if(w.weight[j]>0){
                auto it=parents.find(w.index[j]);if(it==parents.end()||it->second!=SIZE_MAX)continue;
                for(int k=0;k<4;++k)if(w.weight[k]>0&&edge.at(w.index[k])&&!parents.contains(w.index[k]))
                    support[it->first].insert(w.index[k]);
            }
            for(auto& [i,s]:support)if(s.size()==1)parents[i]=*s.begin();
        }
        std::vector<size_t> branch(rig.bones.size(),SIZE_MAX);
        for(size_t i=0;i<rig.bones.size();++i){
            auto j=i;
            for(int depth=0;depth<32;++depth){
                auto key=lower(rig.bones[j]);
                auto parent=lower(rig.parents[j]);
                auto has=[&](const char* s){return key.find(s)!=std::string::npos;};
                // A named decoration can include its former support joint.
                // Follow the actual ancestry. A real spine or limb parent
                // terminates the walk on the next iteration.
                bool accessory=has("ribbon")||has("streamer")||has("obi_")||has("sash")||
                               has("belt")||has("_bow")||key.starts_with("bow")||has("帯")||has("リボン");
                if(auto p=parents.find(j);p!=parents.end()&&p->second!=SIZE_MAX){
                    branch[i]=p->second;
                    overlays.insert(branch[i]);
                    break;
                }
                // Lower-spine pendants share the same outside-surface
                // test. Keep arm, upper chest and hair chains untouched.
                if(parent=="spine"&&(has("flower")||has("_acc"))&&!has("hair")&&!has("arm")){
                    branch[i]=index.at(rig.bones[j]);
                    overlays.insert(branch[i]);
                    break;
                }
                if(waist(key)||has("hair")||has("tail")||has("skirt")||has("skart")||has("apron")||
                   has("leg")||has("thigh")||has("arm")||has("tite")||
                   (!accessory&&(has("spine")||has("chest"))))break;
                if(waist(parent)||parent.empty()){
                    // Some formats omit the connection to the pelvis.
                    if(waist(parent)||accessory)branch[i]=index.at(rig.bones[j]);
                    break;
                }
                auto p=index.find(rig.parents[j]);
                if(p==index.end()||p->second==j)break;
                j=p->second;
            }
        }
        if(std::all_of(branch.begin(),branch.end(),[](size_t i){return i==SIZE_MAX;}))return;
        // An omitted grouping Transform leaves separate loops and tips
        // around the same knot. Keep distinct long chains independent.
        if(rig.origins.size()==branch.size()){
            std::set<std::string> children(rig.parents.begin(),rig.parents.end());
            std::map<std::string,std::vector<size_t>> bows;
            for(size_t i=0;i<branch.size();++i)if(branch[i]==i&&rig.parents[i].empty()){
                auto key=lower(rig.bones[i]);auto cut=key.rfind('_');
                if(cut!=key.npos&&key.find("ribbon")<cut)bows[key.substr(0,cut)].push_back(i);
            }
            for(auto& [name,joints]:bows)if(joints.size()>=2){
                auto root=joints.front();
                auto near=[&](size_t j){
                    if(children.contains(rig.bones[j]))return false;
                    float d=0;
                    for(int k=0;k<3;++k){
                        float dx=rig.origins[j][k]-rig.origins[root][k];d+=dx*dx;
                    }
                    return d<.035f*.035f;
                };
                if(std::all_of(joints.begin(),joints.end(),near)){
                    overlays.insert(root);
                    for(auto j:joints)branch[j]=root;
                }
            }
        }
        // A knot can be a separate mesh weighted entirely to the parent.
        // Record nearby single-driver corners at zero decoration mass.
        // They can follow the knot only as a complete, connected island.
        std::map<size_t,std::vector<RigPoint>> sockets;
        if(rig.origins.size()==edge.size())for(auto [i,j]:parents)
            if(j!=SIZE_MAX)sockets[j].push_back(rig.origins[i]);
        for(size_t p=0;p<rig.parts.size();++p){
            const auto& part=rig.parts[p];
            if(part.attachment!=ExternalPart::Attachment::None)continue;
            for(size_t j=0;j<part.skin.size();++j){
                const auto& w=part.skin[j];
                size_t chosen=SIZE_MAX;float best=0,amount=0;
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    if(edge.at(w.index[k]))amount+=w.weight[k];
                    auto id=branch.at(w.index[k]);
                    if(id==SIZE_MAX)continue;
                    float mass=w.weight[k];
                    for(int l=k+1;l<4;++l)if(w.weight[l]>0&&branch.at(w.index[l])==id)mass+=w.weight[l];
                    if(mass>best){chosen=id;best=mass;}
                }
                if(amount>.001f&&amount<.5f)hem.emplace_back(p,j);
                if(best>.001f)links.push_back({p,j,chosen,best});
                else if(!sockets.empty()&&w.weight[0]>=.999f){
                    auto knot=sockets.find(w.index[0]);
                    if(knot!=sockets.end())for(auto q:knot->second){
                        float d=0;
                        for(int k=0;k<3;++k){
                            float x=q[k]-part.vertices[j][k];d+=x*x;
                        }
                        if(d<.055f*.055f){links.push_back({p,j,knot->first,0});break;}
                    }
                }
            }
        }
    }
    Marks fitted(const ExternalRig& rig)const{
        Marks result;
        if(links.empty())return result;
        result.overlays=overlays;
        for(auto [p,j]:hem)result.border.insert(rig.parts.at(p).vertices.at(j));
        for(auto [p,j,i,w]:links){
            const auto& point=rig.parts.at(p).vertices.at(j);
            auto [it,fresh]=result.ornaments.try_emplace(point,i,w);
            if(!fresh&&w>it->second.second)it->second={i,w};
        }
        return result;
    }
};
}
