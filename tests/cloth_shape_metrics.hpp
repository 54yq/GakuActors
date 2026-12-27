#pragma once
#include "../src/ExternalCloth.hpp"
#include <map>
#include <set>
#include <stdexcept>

// Offline geometry checks, independent of the solver's own bend limits.
// Bind-space points use metres. Supply the same topology before and after
// contact, both in a common space. The caller selects the garment panels.
namespace GakuActors::ClothTest {
using C=ExternalCloth;
using P=C::P;
using Points=std::vector<P>;
using Face=std::array<size_t,3>;
using Triangle=std::array<P,3>;

inline float length(P v){return std::sqrt(C::dot(v,v));}
inline P direction(P v){return C::mul(v,1/std::max(length(v),1.e-12f));}
inline float angle(P a,P b,P p,P q){
    auto axis=C::sub(b,a);
    auto x=direction(C::cross(axis,C::sub(p,a)));
    auto y=direction(C::cross(C::sub(q,a),axis));
    return std::acos(std::clamp(C::dot(x,y),-1.f,1.f))*57.29577951f;
}
struct Hinge {
    size_t a,b,p,q;
    float rest;
    bool sharp(const Points& v)const{
        float turn=angle(v[a],v[b],v[p],v[q]);
        return turn>=70 && turn-rest>=45;
    }
};
struct Shape {
    std::vector<Face> faces;
    std::vector<Hinge> hinges;
    size_t size;
    Shape(const Points& rest,const std::vector<Face>& mesh):faces(mesh),size(rest.size()){
        std::map<std::pair<size_t,size_t>,std::set<size_t>> pairs;
        for(auto f:faces)for(int k=0;k<3;++k){
            if(f[k]>=size)throw std::out_of_range("Panel index");
            pairs[std::minmax(f[k],f[(k+1)%3])].insert(f[(k+2)%3]);
        }
        for(const auto& [edge,opposite]:pairs){
            if(opposite.size()!=2)continue;
            auto [a,b]=edge;
            auto p=*opposite.begin(),q=*opposite.rbegin();
            auto e=C::sub(rest[b],rest[a]);
            auto height=[&](size_t i){return length(C::cross(direction(e),C::sub(rest[i],rest[a])));};
            // Ignore slivers, open hems and authored pleats.
            if(length(e)<.002f||std::min(height(p),height(q))<.001f)continue;
            float value=angle(rest[a],rest[b],rest[p],rest[q]);
            if(value<=60)hinges.push_back({a,b,p,q,value});
        }
    }
    struct Counts {
        size_t prior{},sharp{},created{},removed{},flips{};
        float stretch=1;
    };
    Counts measure(const Points& posed,const Points& result,float scale=1)const{
        if(posed.size()!=size||result.size()!=size||!std::isfinite(scale)||scale<=0)
            throw std::invalid_argument("Panel sample mismatch");
        for(size_t i=0;i<size;++i)if(!std::isfinite(length(posed[i])+length(result[i])))
            throw std::invalid_argument("Non-finite panel point");
        Counts counts;
        for(const auto& h:hinges){
            bool prior=h.sharp(posed),now=h.sharp(result);
            counts.prior+=prior;counts.sharp+=now;
            counts.created+=now&&!prior;counts.removed+=prior&&!now;
        }
        for(auto f:faces){
            auto normal=[&](const Points& v){
                return C::cross(C::sub(v[f[1]],v[f[0]]),C::sub(v[f[2]],v[f[0]]));
            };
            if(C::dot(normal(posed),normal(result))<0)++counts.flips;
            for(int k=0;k<3;++k){
                auto a=f[k],b=f[(k+1)%3];
                float base=std::max(length(C::sub(posed[a],posed[b])),.005f*scale);
                counts.stretch=std::max(counts.stretch,length(C::sub(result[a],result[b]))/base);
            }
        }
        return counts;
    }
};

// Strictly interior segment tests avoid counting a common endpoint. This
// diagnostic does not measure coplanar overlap or continuous swept contacts.
inline bool intersects(const Triangle& a,const Triangle& b){
    auto hit=[](P x,P y,const Triangle& f){
        auto u=C::sub(f[1],f[0]),v=C::sub(f[2],f[0]),d=C::sub(y,x),p=C::cross(d,v);
        float det=C::dot(u,p);if(std::abs(det)<1.e-10f)return false;
        auto r=C::sub(x,f[0]),q=C::cross(r,u);
        float s=C::dot(r,p)/det,t=C::dot(d,q)/det,h=C::dot(v,q)/det;
        return s>=0&&t>=0&&s+t<=1&&h>0&&h<1;
    };
    for(int k=0;k<3;++k)if(hit(a[k],a[(k+1)%3],b)||hit(b[k],b[(k+1)%3],a))return true;
    return false;
}
} // namespace GakuActors::ClothTest
