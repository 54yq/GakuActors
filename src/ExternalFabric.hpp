#pragma once
#include "ExternalCloth.hpp"
#include <cstring>
#include <unordered_map>

namespace GakuActors {
// SCSP landmark probes address the authored corners, including UV seams.
// Store just the forward table for meshes that used to keep that layout.
// It is never traversed by the animation or rendering paths.
struct RenderLandmarks {
    size_t vertexCount{};
    std::vector<int> indices;
    size_t lookup(size_t source)const{
        auto i=size_t(indices.at(source));
        if(i>=vertexCount)throw std::out_of_range("Landmark outside packed mesh");
        return i;
    }
};

// Only consume proven aliases in an expanded triangle stream. Collision and
// fitting keep their original indices, including independently moving corners.
struct RenderPacking {
    std::vector<int> source,packed,draw;
    bool build(const std::vector<int>& original,const std::vector<int>& indices,size_t n){
        source.clear();packed.clear();draw.clear();
        if(n!=original.size()||indices.size()!=n)return false;
        // A winding correction can swap corners. The draw order and the
        // driver's vertex IDs must therefore use different lookup tables.
        std::vector<int> canonical(n,-1);
        for(size_t i=0;i<n;++i){
            const int v=original[i],alias=indices[i];
            if(v<0||size_t(v)>=n||alias<0||size_t(alias)>=n||
               canonical[v]!=-1||(alias!=v&&canonical[alias]!=alias))return false;
            canonical[v]=alias;
        }
        packed.resize(n);
        for(size_t i=0;i<n;++i){
            if(canonical[i]==int(i)){
                packed[i]=int(source.size());source.push_back(int(i));
            }
        }
        if(source.size()==n){source.clear();packed.clear();return false;}
        for(size_t i=0;i<n;++i)packed[i]=packed[canonical[i]];
        draw.reserve(n);
        for(int v:original)draw.push_back(packed[v]);
        return true;
    }
    template<class T> std::vector<T> gather(const std::vector<T>& values)const{
        std::vector<T> result;result.reserve(source.size());
        for(int i:source)result.push_back(values.at(i));
        return result;
    }
    template<class V> void remap(V& items)const{
        std::erase_if(items,[&](const auto& v){return source.at(packed.at(v.index))!=int(v.index);});
        for(auto& v:items)v.index=packed.at(v.index);
    }
    void remap(ExternalCloth::Panel& p)const{
        std::erase_if(p.links,[&](auto link){return size_t(source.at(packed.at(link.first)))!=link.first;});
        for(auto& link:p.links)link.first=packed.at(link.first);
        for(auto& c:p.corners)c.vertex=packed.at(c.vertex);
        p.count=source.size();
    }
};
// Reuse draw indices only. The original collision topology, vertex order,
// morph arrays and runtime write destinations remain intact.
struct DrawCorners {
    using UV=std::array<float,2>;
    using Color=std::array<unsigned char,4>;
    using Tangent=std::array<float,4>;
    static size_t reuse(std::vector<int>& indices,const ExternalPart& p,
        const std::vector<RigPoint>& normals,const std::vector<RigWeight>& skin,
        const std::vector<Color>& colors,const std::vector<Tangent>& tangents,
        const std::vector<UV>* second,const ExternalCloth::Panel* panel,
        const std::vector<int>& rim){
        const auto n=p.vertices.size();
        if(p.uv.size()!=n||normals.size()!=n||skin.size()!=n||colors.size()!=n||
           (!tangents.empty()&&tangents.size()!=n)||(second&&second->size()!=n)||
           (!rim.empty()&&rim.size()!=n))return 0;
        for(auto& m:p.morphs)if(m.delta.size()!=n)return 0;
        for(int j:indices)if(j<0||size_t(j)>=n)return 0;
        std::vector<size_t> node(n,SIZE_MAX);
        if(panel)for(auto [j,k]:panel->links){
            if(j>=n||k==SIZE_MAX||node[j]!=SIZE_MAX)return 0;
            node[j]=k;
        }
        // A partially linked boundary triangle does not produce a patch in
        // Panel::prepareFrames. Its linked corners follow their cloth nodes,
        // but their normals and tangents remain exactly as authored. Protect
        // every actual patch corner, even if its rest normal happens to match.
        std::vector<unsigned char> rotating;
        if(panel&&panel->normalBuffer&&!panel->patches.empty()){
            rotating.resize(n);
            for(const auto& f:panel->patches)for(int index:f.corner){
                if(size_t(index)>=panel->corners.size())return 0;
                const auto v=size_t(panel->corners[index].vertex);
                if(v>=n||node[v]==SIZE_MAX)return 0;
                rotating[v]=1;
            }
        }
        auto equal=[&](int i,int j){
            auto same=[&](const auto& a){return !std::memcmp(&a[i],&a[j],sizeof(a[i]));};
            if(node[i]!=node[j]||!same(p.vertices)||!same(p.uv)||!same(normals)||
               !same(skin)||!same(colors)||(!rim.empty()&&!same(rim))||
               (!tangents.empty()&&!same(tangents))||(second&&!same(*second)))return false;
            for(auto& m:p.morphs)if(!same(m.delta))return false;
            return true;
        };
        auto hash=[&](int i){
            auto v=p.vertices[i];
            return std::hash<float>{}(v[0])^(std::hash<float>{}(v[1])<<1)^
                (std::hash<float>{}(v[2])<<2)^(node[i]*2654435761u);
        };
        std::unordered_map<int,int,decltype(hash),decltype(equal)> seen(0,hash,equal);
        seen.reserve(n);
        size_t changed=0;
        for(auto& j:indices){
            if(!rotating.empty()&&rotating[j])continue;
            int first=seen.try_emplace(j,j).first->second;
            changed+=j!=first;j=first;
        }
        return changed;
    }
};
// Campus opaque variants do not flip the normal for back-facing pixels.
// Keep closed surfaces single-sided. Only open sheets need a reverse winding.
// Build this after fitting so the extra render corners never enter collision,
// bone assignment, morph fitting or the original topology analysis.
struct FabricSides {
    std::vector<int> mirroredSources;
    size_t added{};
    using P=RigPoint;
    using C=ExternalCloth;
    // A generated reverse triangle puts an inverted hull exactly on the
    // base surface when all three outline widths are zero. The renderer
    // must keep the outline pass for other triangles. Retain both sides,
    // using the smallest native outline depth step only on flat shells.
    size_t biasCoplanarShell(const ExternalPart& part,std::vector<DrawCorners::Color>& colors,
                             size_t active)const{
        const auto& tri=part.triangles;
        const size_t n=colors.size();
        if(!active||!added||added>tri.size()/3||n!=part.vertices.size()||mirroredSources.size()>n)return 0;
        const size_t first=n-mirroredSources.size();
        size_t changed=0;
        auto bias=[&](int a,int b,int c){
            if((colors.at(a)[2]|colors.at(b)[2]|colors.at(c)[2])&15)return;
            for(int i:{a,b,c}){
                auto& blue=colors[i][2];
                if(!blue){blue=16;++changed;}
            }
        };
        // Use the actual appended triangles. Indexed meshes can share a
        // reverse corner and the two windings can have different masks.
        for(size_t k=tri.size()-3*added;k<tri.size();k+=3){
            int a=tri[k],b=tri[k+1],c=tri[k+2];
            bias(a,b,c);
            bias(mirroredSources.at(a-first),mirroredSources.at(b-first),mirroredSources.at(c-first));
        }
        return changed;
    }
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
    void append(ExternalPart& part, C::Panel* panel,const C& cloth,std::vector<unsigned char>* skinMask=nullptr,
                std::vector<float>* edgeScale=nullptr){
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
        const bool extendEdge=edgeScale&&edgeScale->size()==count;
        std::vector<int> mirror(count,-1);
        for(int f:faces)for(int k:{0,2,1}){
            const int i=part.triangles[3*f+k];
            int& j=mirror.at(i);
            if(j<0){
                j=int(part.vertices.size());
                mirroredSources.push_back(i);
                part.vertices.push_back(part.vertices.at(i));
                part.normals.push_back(C::mul(part.normals.at(i),-1));
                part.uv.push_back(part.uv.at(i));
                part.skin.push_back(part.skin.at(i));
                if(extendMask)skinMask->push_back(skinMask->at(i));
                if(extendEdge)edgeScale->push_back(edgeScale->at(i));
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
