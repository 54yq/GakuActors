#pragma once
#include "ExternalFbx.hpp"
#include <cmath>

// PMX-space skinning for MMDExport row-vector world poses. Operate on the
// unscaled, unnormalised PMX stream. Keep the order of float32 operations:
// MMD evaluates the exported pivot and the transformed vertex differently.
namespace GakuActors::pmx_model {
struct BdefPose {
    std::vector<RigMatrix> skin;
    size_t inherited{}, rotations{}, translations{};

    static RigPoint transform(const RigPoint& p,const RigMatrix& m){
        RigPoint out{};
        for(int j=0;j<3;++j)
            out[j]=((p[0]*m[j]+p[1]*m[j+4])+p[2]*m[j+8])+m[j+12];
        return out;
    }
    BdefPose(const std::vector<RigPoint>& origin,const std::vector<int>& parents,
             const std::vector<RigMatrix>& world):skin(world){
        if(origin.size()!=skin.size()||parents.size()!=skin.size())
            throw std::runtime_error("Invalid PMX skeleton size");
        std::vector<unsigned char> state(world.size());
        std::vector<size_t> path;
        for(size_t start=0;start<skin.size();++start){
            for(int k=int(start);k!=-1;k=parents[k]){
                if(k<0||size_t(k)>=skin.size())throw std::runtime_error("Invalid PMX parent");
                if(state[k]==2)break;
                if(state[k])throw std::runtime_error("PMX parent cycle");
                state[k]=1;
                path.push_back(k);
            }
            while(!path.empty()){
                size_t i=path.back();path.pop_back();
                auto& m=skin[i];
                for(float f:m)if(!std::isfinite(f))throw std::runtime_error("Nonfinite PMX pose");
                const RigPoint& v=origin[i];
                RigPoint xy{},z{};
                for(int j=0;j<3;++j){
                    xy[j]=v[0]*m[j]+v[1]*m[j+4];
                    z[j]=v[2]*m[j+8];
                }
                auto valid=[&](const RigMatrix& t){
                    for(int j=0;j<3;++j)
                        if(xy[j]+(z[j]+t[j+12])!=world[i][j+12])return false;
                    return true;
                };
                state[i]=2;
                RigPoint pivot=v;
                if(int p=parents[i];p>=0){
                    auto& parent=skin[p];
                    // Same rotation alone cannot establish rigid inheritance.
                    bool same=true;
                    for(int r=0;r<3;++r)for(int j=0;j<3;++j)
                        same&=m[r*4+j]==parent[r*4+j];
                    if(same&&valid(parent)){
                        for(int j=0;j<3;++j)m[j+12]=parent[j+12];
                        ++inherited;
                        continue;
                    }
                    pivot=transform(v,parent);
                }
                for(int j=0;j<3;++j)m[j+12]=pivot[j]-(xy[j]+z[j]);
                if(valid(m)){++rotations;continue;}
                // Rounded world positions do not uniquely determine local
                // translations. Count these separately and verify projection.
                for(int j=0;j<3;++j){
                    float target=world[i][j+12];
                    float t=(target-xy[j])-z[j];
                    // Inverting the two rounded additions can land one
                    // representable step away. Require an exact forward
                    // projection even when the adjacent value is used.
                    float projected=xy[j]+(z[j]+t);
                    if(projected!=target)
                        t=std::nextafter(t,projected<target?INFINITY:-INFINITY);
                    m[j+12]=t;
                }
                if(!valid(m))throw std::runtime_error("Unresolved PMX world position");
                ++translations;
            }
        }
    }
    RigPoint deform(const RigPoint& vertex,const RigWeight& w)const{
        RigPoint out{};
        for(int k=0;k<4;++k)if(w.weight[k]>0){
            auto p=transform(vertex,skin.at(w.index[k]));
            for(int j=0;j<3;++j)out[j]+=p[j]*w.weight[k];
        }
        return out;
    }
};
}
