#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <limits>
#include <map>
#include <vector>

namespace GakuActors {
// Keep SCSP's source chains, including their unweighted tips, as a coarse
// contact proxy. Imported vertex order is still available before mesh cuts.
struct SkirtChains {
    using Index=uint32_t;
    static constexpr Index none=UINT32_MAX;
    struct Link {size_t part,vertex;Index node;};
    std::vector<Link> links;
    std::map<RigPoint,Index> nodes;
    Index count{};
    explicit SkirtChains(const ExternalRig& rig){
        if(rig.profile!="SCSP"||rig.parents.size()!=rig.bones.size()||
           rig.origins.size()!=rig.bones.size())return;
        std::map<std::string,size_t> joints;
        for(size_t i=0;i<rig.bones.size();++i)if(rig.bones[i].starts_with("Skirt_"))
            joints.emplace(rig.bones[i],i);
        if(joints.empty())return;
        std::map<std::string,Index> groups;
        std::vector<std::array<RigPoint,3>> chains;
        for(const auto& [name,tip]:joints){
            if(!name.ends_with("end"))continue;
            auto mid=joints.find(rig.parents[tip]);
            if(mid==joints.end())continue;
            auto root=joints.find(rig.parents[mid->second]);
            if(root==joints.end()||groups.contains(root->first)||groups.contains(mid->first))continue;
            groups[root->first]=groups[mid->first]=groups[name]=count;
            chains.push_back({rig.origins[root->second],rig.origins[mid->second],rig.origins[tip]});
            count+=3;
        }
        if(!count)return;
        std::vector<Index> source;
        for(const auto& name:rig.bones){
            auto it=groups.find(name);source.push_back(it==groups.end()?none:it->second);
        }
        for(size_t i=0;i<rig.parts.size();++i){
            const auto& part=rig.parts[i];
            for(size_t j=0;j<part.skin.size()&&j<part.vertices.size();++j){
                const auto& w=part.skin[j];float weight=0;Index start=none;
                for(int k=0;k<4;++k)if(w.weight[k]>weight&&size_t(w.index[k])<source.size()&&source[w.index[k]]!=none){
                    weight=w.weight[k];start=source[w.index[k]];
                }
                if(start==none)continue;
                Index node=none;float best=std::numeric_limits<float>::max();
                for(Index n=0;n<3;++n){
                    float d=0;
                    for(int a=0;a<3;++a){
                        float t=part.vertices[j][a]-chains[start/3][n][a];d+=t*t;
                    }
                    if(d<best){best=d;node=start+n;}
                }
                if(node!=none)links.push_back({i,j,node});
            }
        }
    }
    void fitted(const ExternalRig& rig){
        for(auto [part,vertex,node]:links){
            if(part>=rig.parts.size()||vertex>=rig.parts[part].vertices.size())continue;
            auto [it,added]=nodes.emplace(rig.parts[part].vertices[vertex],node);
            if(!added&&it->second!=node)it->second=none;
        }
        links.clear();
    }
};

// A node suggests a separating plane, never a displacement. The test uses
// all three live vertices and the original interpolated leg surface. Even
// a poor match can only cost an extra test, never change the correction.
struct ExternalSkirtProxy {
    using Face=std::array<size_t,3>;
    using Index=SkirtChains::Index;
    struct Block {uint64_t contact{},strain{};};
    std::vector<Index> node;
    std::vector<int> axis;
    struct Mask {size_t block;uint64_t bits;};
    std::vector<size_t> start;
    std::vector<Mask> adjacent;
    std::vector<Block> dirty;
    size_t mapped{};
    bool local{};
    uint64_t rejected{},visits{},possible{};
    template<class Nodes>
    void prepare(const SkirtChains& source,const Nodes& points,const std::vector<Face>& faces){
        *this=ExternalSkirtProxy{};
        if(source.nodes.empty()||faces.empty())return;
        std::vector<Index> owner(points.size(),SkirtChains::none);
        for(size_t i=0;i<points.size();++i)if(auto it=source.nodes.find(points[i].rest);it!=source.nodes.end())
            owner[i]=it->second;
        for(auto [a,b,c]:faces){
            auto x=owner[a],y=owner[b],z=owner[c];
            auto id=(x==y||x==z)?x:(y==z?y:SkirtChains::none);
            mapped+=id!=SkirtChains::none;node.push_back(id);
        }
        if(!mapped){node.clear();return;}
        axis.assign(source.count,-1);
        // Store incident faces as ordered bit sets. Changing a seam vertex
        // wakes *all* incident faces, including adjacent chains and linings.
        std::vector<std::vector<Mask>> fan(points.size());
        for(size_t i=0;i<faces.size();++i)for(auto v:faces[i]){
            auto& f=fan[v];
            if(f.empty()||f.back().block!=i/64)f.push_back({i/64,0});
            f.back().bits|=uint64_t(1)<<(i%64);
        }
        for(auto& f:fan){
            start.push_back(adjacent.size());
            adjacent.insert(adjacent.end(),f.begin(),f.end());
        }
        start.push_back(adjacent.size());
        dirty.resize((faces.size()+63)/64);
    }
    void reset(){
        local=!dirty.empty();
        if(local)std::fill(dirty.begin(),dirty.end(),Block{~uint64_t(0),~uint64_t(0)});
    }
    void touch(const Face& face){
        if(!local)return;
        for(auto v:face)for(size_t j=start[v];j<start[v+1];++j){
            auto [b,mask]=adjacent[j];
            dirty[b].contact|=mask;
            dirty[b].strain|=mask;
        }
    }
    // Read the live mask on each advance. In-place writes to later faces
    // take effect in this pass, writes to earlier ones in the next pass.
    template<bool Contact>
    size_t next(size_t index,size_t size){
        if(!local)return index;
        while(index<size){
            auto& b=dirty[index/64];
            auto& mask=Contact?b.contact:b.strain;
            auto pending=mask&(~uint64_t(0)<<(index%64));
            if(!pending){index=(index/64+1)*64;continue;}
            auto n=(index/64)*64+std::countr_zero(pending);
            mask^=pending&(~pending+uint64_t(1));
            return n;
        }
        return size;
    }
};
}
