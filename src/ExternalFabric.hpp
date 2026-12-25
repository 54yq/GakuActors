#pragma once
#include "ExternalCloth.hpp"

namespace GakuActors {
// Campus opaque variants do not flip the normal for back-facing pixels.
// Keep closed surfaces single-sided. Only open sheets need a reverse winding.
// Build this after fitting so the extra render corners never enter collision,
// bone assignment, morph fitting or the original topology analysis.
struct FabricSides {
    size_t added{};
    using P=RigPoint;
    using C=ExternalCloth;
    static std::vector<int> openTriangles(const ExternalPart& part){
        const auto& tris=part.triangles;
        std::map<P,int> weld;
        std::vector<int> ids;
        for(auto p:part.vertices)ids.push_back(weld.try_emplace(p,int(weld.size())).first->second);
        std::vector<int> parent(tris.size()/3);
        auto root=[&](int i){
            while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}
            return i;
        };
        struct Edge { int first=-1,count=0; };
        std::map<std::pair<int,int>,Edge> edges;
        std::map<std::array<int,3>,int> copies;
        std::vector<std::array<int,3>> keys(parent.size());
        for(int i=0;i<int(parent.size());++i){
            parent[i]=i;
            auto& key=keys[i];
            for(int j=0;j<3;++j)key[j]=ids.at(tris[3*i+j]);
            std::sort(key.begin(),key.end());
            if(key[0]==key[1]||key[1]==key[2])continue;
            ++copies[key];
            for(int j=0;j<3;++j){
                auto& e=edges[std::minmax(key[j],key[(j+1)%3])];
                if(!e.count++)e.first=i;
                else parent[root(i)]=root(e.first);
            }
        }
        std::vector<bool> open(parent.size());
        for(auto& [_,e]:edges)if(e.count==1)open[root(e.first)]=true;
        std::vector<int> out;
        for(int i=0;i<int(parent.size());++i)
            if(open[root(i)]&&copies[keys[i]]==1)out.push_back(i);
        return out;
    }
    void append(ExternalPart& part, C::Panel* panel,const C& cloth,std::vector<unsigned char>* skinMask=nullptr){
        auto faces=openTriangles(part);
        if(faces.empty())return;
        const size_t count=part.vertices.size();
        // A hem may be open even though its two walls are authored.
        // Do not put a mirror of the lining in front of the outer fabric.
        if(panel&&!cloth.layers.empty()){
            std::vector<bool> paired(count),linked(cloth.cloth.size());
            for(auto& pair:cloth.layers)linked[pair.inner]=linked[pair.outer]=true;
            for(auto [corner,node]:panel->links)paired[corner]=linked.at(node);
            std::erase_if(faces,[&](int f){
                int n=0;
                for(int i=0;i<3;++i)n+=paired[part.triangles[3*f+i]];
                return n>=2;
            });
        }
        const bool extendMask=skinMask&&skinMask->size()==count;
        std::vector<int> mirror(count,-1);
        for(int f:faces)for(int k:{0,2,1}){
            const int i=part.triangles[3*f+k];
            int& j=mirror.at(i);
            if(j<0){
                j=int(part.vertices.size());
                part.vertices.push_back(part.vertices.at(i));
                part.normals.push_back(C::mul(part.normals.at(i),-1));
                part.uv.push_back(part.uv.at(i));
                part.skin.push_back(part.skin.at(i));
                if(extendMask)skinMask->push_back(skinMask->at(i));
                for(auto& m:part.morphs)m.delta.push_back(m.delta.at(i));
            }
            part.triangles.push_back(j);
        }
        if(panel&&!panel->links.empty()){
            for(size_t i=0,n=panel->links.size();i<n;++i){
                auto [j,node]=panel->links[i];
                if(mirror.at(j)>=0)panel->links.emplace_back(mirror[j],node);
            }
            panel->count=part.vertices.size();
        }
        added=faces.size();
    }
};
}
