#pragma once
#include "ExternalPmx.hpp"
#include "PmxBdef.hpp"

namespace GakuActors::pmx_model {
// Authored PMX axes and units. The input vertex already includes morph deltas.
struct MotionPose {
    std::vector<RigMatrix> skin;
    RigPoint deform(const RigPoint& vertex,const RigWeight& w)const{
        RigPoint out{};
        for(int k=0;k<4;++k)if(w.weight[k]>0){
            auto p=BdefPose::transform(vertex,skin.at(w.index[k]));
            for(int j=0;j<3;++j)out[j]+=p[j]*w.weight[k];
        }
        return out;
    }
};

// Local keys use the original PMX indices. Translation is a displacement
// in parent axes, not the translated origin of a world or skin matrix.
inline MotionPose pose(const SourceTables& tab,const std::map<int,RigMatrix>& local){
    constexpr RigMatrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const size_t n=tab.pivots.size();
    if(n==0||n!=tab.parents.size()||(!tab.grants.empty()&&tab.grants.size()!=n))
        throw std::runtime_error("Invalid PMX motion skeleton");
    auto check=[](const RigMatrix& m){
        for(float x:m)if(!std::isfinite(x))throw std::runtime_error("Nonfinite PMX motion");
        if(m[3]!=0||m[7]!=0||m[11]!=0||m[15]!=1)
            throw std::runtime_error("Non-affine PMX motion");
    };
    auto rotate=[&](const RigMatrix& a,const RigMatrix& b){
        auto r=identity;
        for(int i=0;i<3;++i)for(int j=0;j<3;++j)
            r[4*i+j]=(a[j]*b[4*i]+a[j+4]*b[4*i+1])+a[j+8]*b[4*i+2];
        return r;
    };
    MotionPose result;
    auto& skin=result.skin;
    skin.assign(n,identity);
    for(const auto& [i,m]:local){
        if(i<0||size_t(i)>=n)throw std::runtime_error("Invalid PMX motion index");
        check(m);
        skin[i]=m;
    }
    // Grant dependencies and parent chains have independent orderings.
    // Resolve both iteratively, including links to later records.
    auto ordered=[&](auto edge,auto apply){
        std::vector<unsigned char> state(n);
        std::vector<int> path;
        for(size_t start=0;start<n;++start){
            for(int k=int(start);k!=-1;k=edge(k)){
                if(k<0||size_t(k)>=n)throw std::runtime_error("Invalid PMX motion link");
                if(state[k]==2)break;
                if(state[k])throw std::runtime_error("PMX motion dependency cycle");
                state[k]=1;
                path.push_back(k);
            }
            while(!path.empty()){
                int i=path.back();path.pop_back();
                apply(i,edge(i));
                state[i]=2;
            }
        }
    };
    if(!tab.grants.empty())ordered([&](int i){return tab.grants[i].source;},[&](int i,int donor){
        if(donor<0)return;
        auto g=grantDelta(skin[donor],tab.grants[i]);
        if(g==identity)return;
        auto r=rotate(skin[i],g);
        for(int j=12;j<15;++j)r[j]=skin[i][j]+g[j];
        check(r);
        skin[i]=r;
    });
    ordered([&](int i){return tab.parents[i];},[&](int i,int parent){
        const auto& p=parent<0?identity:skin[parent];
        const auto& v=tab.pivots[i];
        for(float x:v)if(!std::isfinite(x))throw std::runtime_error("Nonfinite PMX pivot");
        auto d=skin[i];
        RigPoint shift{d[12],d[13],d[14]};
        d[12]=d[13]=d[14]=0;
        auto r=parent<0?d:rotate(p,d);
        // A root rotates about its own authored pivot. A child receives
        // the parent's displaced pivot. Idle children inherit the matrix
        // directly, avoiding cancellation on an already transformed pivot.
        if(parent>=0&&d==identity)r=p;
        else{
            auto pivot=parent<0?v:BdefPose::transform(v,p);
            for(int j=0;j<3;++j)
                r[12+j]=pivot[j]-((v[0]*r[j]+v[1]*r[4+j])+v[2]*r[8+j]);
        }
        if(shift!=RigPoint{})for(int j=0;j<3;++j)
            r[12+j]+=(shift[0]*p[j]+shift[1]*p[4+j])+shift[2]*p[8+j];
        check(r);
        skin[i]=r;
    });
    return result;
}
} // namespace GakuActors::pmx_model
