#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

namespace GakuActors {
// A closed lining can have several horizontal rings between its centre
// fan and the vertical return. They close the mesh through the legs and
// must not generate outward contacts. Keep the render mesh intact.
struct ExternalSkirtCap {
    using Face=std::array<size_t,3>;
    using Edge=std::pair<size_t,size_t>;
    template<class C> static void separate(C& c,bool expand){
        std::vector<unsigned> degree(c.cloth.size());
        for(auto f:c.faces)for(auto i:f)++degree[i];
        std::vector<unsigned char> seed(c.cloth.size());
        bool any=false;
        for(size_t i=0;i<degree.size();++i)if(degree[i]>=10){
            auto p=C::sub(c.cloth[i].rest,c.center);
            if(std::hypot(p[0],p[2])<.055f){seed[i]=1;any=true;}
        }
        if(!any)return;
        std::vector<unsigned char> cap(c.faces.size());
        std::vector<size_t> queue;
        std::map<Edge,std::vector<size_t>> adjacent;
        for(size_t j=0;j<c.faces.size();++j){
            auto f=c.faces[j];
            cap[j]=seed[f[0]]||seed[f[1]]||seed[f[2]];
            if(!expand)continue;
            auto p=c.cloth[f[0]].rest;
            auto n=C::cross(C::sub(c.cloth[f[1]].rest,p),C::sub(c.cloth[f[2]].rest,p));
            if(n[1]*n[1]<=.64f*C::dot(n,n))continue;
            if(cap[j])queue.push_back(j);
            for(int k=0;k<3;k++)adjacent[std::minmax(f[k],f[(k+1)%3])].push_back(j);
        }
        // Cross full edges only. A common vertex or an overlapping layer
        // does not connect panels. Stop at the first steep return fold.
        for(size_t i=0;i<queue.size();++i){
            auto f=c.faces[queue[i]];
            for(int k=0;k<3;k++){
                auto& neighbours=adjacent.at(std::minmax(f[k],f[(k+1)%3]));
                if(neighbours.size()!=2)continue;
                for(auto j:neighbours)if(!cap[j]){cap[j]=1;queue.push_back(j);}
            }
        }
        size_t out=0;
        for(size_t i=0;i<c.faces.size();++i){
            if(cap[i])c.caps.push_back(c.faces[i]);
            else c.faces[out++]=c.faces[i];
        }
        c.faces.resize(out);
    }
};
}
