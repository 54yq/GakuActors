#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors::Scsp {
// Composite eyes contain iris and white on the same deforming sheet. Some
// imports have the shading normals of an inward-facing hollow sphere. Fit
// the carrier's sclera field in eye-local 2D instead of lighting that bowl.
struct ScleraField {
    struct Sample {float x,y;RigPoint n;};
    struct Bounds {
        float left=1e9f,right=-1e9f,low=1e9f,high=-1e9f;
        void add(const RigPoint& p){
            left=std::min(left,p[0]);right=std::max(right,p[0]);
            low=std::min(low,p[1]);high=std::max(high,p[1]);
        }
        bool valid()const{return right-left>.001f&&high-low>.001f;}
        float x(float v)const{return (v-left)/(right-left);}
        float y(float v)const{return (v-low)/(high-low);}
    };
    std::array<std::vector<Sample>,2> eyes;
    bool prepare(const std::vector<RigPoint>& points,const std::vector<RigPoint>& normals,
                 const std::set<int>& indices){
        eyes={};
        if(points.size()!=normals.size()||indices.size()<16||indices.size()>4096)return false;
        Bounds bounds[2];
        for(int i:indices){
            if(size_t(i)>=points.size())return false;
            const auto& p=points[i];const auto& n=normals[i];
            const float sq=n[0]*n[0]+n[1]*n[1]+n[2]*n[2];
            if(!std::isfinite(p[0])||!std::isfinite(p[1])||!(p[2]>0&&n[2]>.5f&&std::abs(sq-1)<.02f))return false;
            bounds[p[0]>0].add(p);
        }
        if(!bounds[0].valid()||!bounds[1].valid())return false;
        for(int i:indices){
            const auto& p=points[i];const int side=p[0]>0;
            const auto& b=bounds[side];
            eyes[side].push_back({b.x(p[0]),b.y(p[1]),normals[i]});
        }
        if(eyes[0].size()>=8&&eyes[1].size()>=8)return true;
        eyes={};return false;
    }
    size_t fit(const ExternalPart& part,std::vector<RigPoint>& out)const{
        if(part.vertices.empty()||part.normals.size()!=part.vertices.size()||!out.empty())return 0;
        const int side=part.vertices[0][0]>0;
        if(eyes[side].empty())return 0;
        Bounds b;
        for(size_t i=0;i<part.vertices.size();++i){
            const auto& p=part.vertices[i];
            if(!std::isfinite(p[0])||!std::isfinite(p[1])||(p[0]>0)!=side||
               !(p[2]>0&&part.normals[i][2]<0))return 0;
            b.add(p);
        }
        if(!b.valid())return 0;
        out.reserve(part.vertices.size());
        for(const auto& p:part.vertices){
            const float x=b.x(p[0]),y=b.y(p[1]);
            RigPoint n{};
            for(const auto& s:eyes[side]){
                float dx=s.x-x,dy=s.y-y;
                float d=.01f+dx*dx+dy*dy;
                float w=1.f/(d*d);
                for(int k=0;k<3;++k)n[k]+=w*s.n[k];
            }
            float len=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
            if(!(len>0&&std::isfinite(len))){out.clear();return 0;}
            for(float& v:n)v/=len;
            out.push_back(n);
        }
        return out.size();
    }
};
}
