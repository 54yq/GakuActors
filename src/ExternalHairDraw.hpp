#pragma once
#include "ExternalHair.hpp"
#include "ExternalScsp.hpp"
#include "ExternalOutline.hpp"
#include "ExternalCloth.hpp"

namespace GakuActors {
// A render-only view, built after fitting the original hair sections. Adjacent
// sections can share one skinning palette and one draw per pass. The original
// rig, simulation nodes, face order and reflection UV lookup stay independent.
struct HairDraw {
    struct Slice { std::string name; size_t first; };
    ExternalPart geometry;
    std::vector<EyeUV> reflection;
    std::vector<Slice> slices;
    std::vector<std::pair<size_t,size_t>> links;
    using Panel=ExternalCloth::Panel;

    static bool compatible(const Outline::Material* a,const Outline::Material* b){
        return a&&b&&a->width>0&&a->color[3]>0&&a->width==b->width&&
               a->color==b->color&&a->line==b->line;
    }
    static bool valid(const ExternalPart& p){
        auto n=p.vertices.size();
        if(n<256||n>65535||n!=p.triangles.size()||n%3||p.uv.size()!=n||
           p.normals.size()!=n||p.skin.size()!=n||!p.morphs.empty()||p.texture.empty()||
           p.neckSurface||p.attachment!=ExternalPart::Attachment::None||
           !p.shoulderContact.empty()||HairField::scspSlot(p.meshName).empty())return false;
        for(size_t i=0;i<n;++i){
            if(p.triangles[i]<0||size_t(p.triangles[i])>=n)return false;
            for(float x:p.vertices[i])if(!std::isfinite(x))return false;
        }
        return true;
    }
    void append(const ExternalPart& p,const std::vector<EyeUV>& uv,const Panel& panel){
        size_t base=geometry.vertices.size();
        slices.push_back({p.meshName,base});
        if(!base)geometry=p;
        else{
            auto extend=[](auto& out,const auto& src){out.insert(out.end(),src.begin(),src.end());};
            extend(geometry.vertices,p.vertices);
            extend(geometry.normals,p.normals);
            extend(geometry.uv,p.uv);
            extend(geometry.skin,p.skin);
            for(int i:p.triangles)geometry.triangles.push_back(int(base)+i);
        }
        reflection.insert(reflection.end(),uv.begin(),uv.end());
        for(auto [v,node]:panel.links)links.emplace_back(base+v,node);
    }
    template<class Key,class Eligible>
    void collect(size_t first,const std::vector<ExternalPart>& parts,
                 const std::vector<Panel>& panels,const HairField& field,
                 const Scsp::Library& lib,const Outline::Cache& ink,Key key,Eligible eligible){
        if(first+1>=parts.size()||parts.size()!=panels.size())return;
        auto candidate=[&](size_t i){
            auto& p=parts[i];
            auto it=field.strandUV.find(&p);
            if(it==field.strandUV.end()||it->second.size()!=p.vertices.size()||
               !valid(p)||!eligible(i))return false;
            auto& panel=panels[i];
            if(panel.mesh||panel.normalBuffer||!panel.patches.empty()||
               panel.links.empty()!=panels[first].links.empty())return false;
            for(auto [v,node]:panel.links)if(v>=p.vertices.size())return false;
            return true;
        };
        if(!candidate(first))return;
        const auto& head=parts[first];
        auto bind=lib.find(key(head));
        auto material=ink.find(head,key(head));
        std::set<RigPoint> previous;
        for(size_t i=first+1;i<parts.size()&&candidate(i);++i){
            const auto& p=parts[i];
            if(head.texture!=p.texture||head.diffuse!=p.diffuse||bind!=lib.find(key(p))||
               !compatible(material,ink.find(p,key(p))))break;
            if((slices.empty()?head.vertices.size():geometry.vertices.size())+p.vertices.size()>65535)break;
            // Outline::fit and ShellDirections group by position. A seam must
            // never acquire neighbours from a different authored section.
            const auto& last=parts[i-1].vertices;
            previous.insert(last.begin(),last.end());
            if(std::any_of(p.vertices.begin(),p.vertices.end(),
                [&](const auto& v){return previous.contains(v);}))break;
            if(slices.empty())append(head,field.strandUV.at(&head),panels[first]);
            append(p,field.strandUV.at(&p),panels[i]);
        }
    }
    // Packing keeps the relative order of surviving source corners. No alias
    // can cross a slice, because all coincident boundaries were rejected.
    static size_t firstVertex(const std::vector<int>& packedSources,size_t first){
        if(packedSources.empty())return first;
        return size_t(std::lower_bound(packedSources.begin(),packedSources.end(),int(first))-packedSources.begin());
    }
};
}
