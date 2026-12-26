#pragma once
#include "ExternalFbx.hpp"
#include <cstring>

namespace GakuActors {
// Render-only copy plan for the final, immutable mesh layout. Never copy
// the gaps: the cloth staging arrays do not own unlinked vertices.
struct ExternalPublish {
    struct Span {size_t first,count;};
    std::vector<Span> spans;
    size_t count{},links{},corners{};
    template<class Panel> bool prepare(const Panel& p){
        spans.clear();
        if(p.links.empty()||!p.count)return false;
        std::vector<unsigned char> selected(p.count);
        for(auto [j,_]:p.links){
            if(j>=p.count||selected[j])return false;
            selected[j]=1;
        }
        if(p.normalBuffer&&!p.patches.empty()){
            // Multiple boundary corners can reference a single render slot.
            // Require an exact match between the position and frame domains.
            size_t remaining=p.links.size();
            for(const auto& c:p.corners){
                const auto j=size_t(c.vertex);
                if(j>=p.count||!selected[j])return false;
                if(selected[j]==1){selected[j]=2;--remaining;}
            }
            if(remaining)return false;
        }
        for(size_t i=0;i<p.count;){
            if(!selected[i]){++i;continue;}
            auto first=i;
            do{++i;}while(i<p.count&&selected[i]);
            spans.push_back({first,i-first});
        }
        count=p.count;links=p.links.size();corners=p.corners.size();
        return true;
    }
    template<class Panel> bool ready(const Panel& p)const{
        return !spans.empty()&&count==p.count&&links==p.links.size()&&corners==p.corners.size()&&
            p.stagedPositions.size()==count&&(!p.normalBuffer||p.patches.empty()||
            (p.stagedNormals.size()==count&&(!p.tangentBuffer||p.stagedTangents.size()==count)));
    }
    bool positions(char* dst,const RigPoint* src)const{
        bool changed=false;
        for(auto [first,n]:spans){
            auto target=dst+first*sizeof(RigPoint);
            const auto bytes=n*sizeof(RigPoint);
            if(std::memcmp(target,src+first,bytes)){
                std::memcpy(target,src+first,bytes);changed=true;
            }
        }
        return changed;
    }
    template<class Panel> void directions(const Panel& p,RigPoint* normals,typename Panel::T* tangents)const{
        for(auto [first,n]:spans){
            std::memcpy(normals+first,p.stagedNormals.data()+first,n*sizeof(RigPoint));
            // Unity owns tangent.w. Staging only writes the first three floats.
            if(tangents)for(size_t j=first;j<first+n;++j)
                std::memcpy(tangents[j].data(),p.stagedTangents[j].data(),3*sizeof(float));
        }
    }
};
}
