#pragma once
#include "ExternalLiveFace.hpp"
#include "ExternalEyeHighlight.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace GakuActors::SekaiFace {
// A split FBX vertex can share its position with the oral cavity, or
// its material with the sclera. Only cross edges on the same UV chart.
using ChartPoint=std::pair<RigPoint,std::array<float,2>>;
struct Charts {
    std::map<int,std::vector<int>> groups;
    explicit Charts(const ExternalPart& p){
        if(p.vertices.size()!=p.uv.size()||p.triangles.size()%3)return;
        std::vector<int> roots(p.vertices.size());
        std::iota(roots.begin(),roots.end(),0);
        auto find=[&](int a){
            while(roots[a]!=a){roots[a]=roots[roots[a]];a=roots[a];}
            return a;
        };
        std::map<ChartPoint,int> corners;
        for(int i=0;i<int(roots.size());++i)
            roots[i]=corners.emplace(ChartPoint{p.vertices[i],p.uv[i]},i).first->second;
        for(size_t k=0;k<p.triangles.size();k+=3){
            const int a=p.triangles[k],b=p.triangles[k+1],c=p.triangles[k+2];
            if(size_t(a)>=roots.size()||size_t(b)>=roots.size()||size_t(c)>=roots.size())return;
            roots[find(b)]=find(a);
            roots[find(c)]=find(a);
        }
        for(int i=0;i<int(roots.size());i++)groups[find(i)].push_back(i);
    }
};
// Some SEKAI exporters write neutral white skin and tint it later.
// Restrict the fallback to neck-bound corners on verified seam charts.
// White sleeves, chokers and other charts must not become skin.
template<class Rim>
inline size_t extendNeck(const ExternalPart& p,const RigPlan& plan,const Rim& rim,
                         std::vector<unsigned char>& skin){
    if(rim.empty()||skin.size()!=p.vertices.size()||p.skin.size()!=skin.size())return 0;
    size_t count=0;
    Charts charts(p);
    for(auto& [id,indices]:charts.groups){
        if(std::none_of(indices.begin(),indices.end(),[&](int i){return rim.contains(i);}))continue;
        for(int i:indices){
            auto& w=p.skin[i];
            float amount=0;
            for(int j=0;j<4;j++)if(w.weight[j]>0&&size_t(w.index[j])<plan.targets.size()){
                auto& name=plan.targets[w.index[j]];
                if(name=="Head"||name=="Neck")amount+=w.weight[j];
            }
            if(!skin[i]&&amount>.05f){skin[i]=1;++count;}
        }
    }
    return count;
}
struct SurfaceFit {
    int lipNormals{},lipFaces{},whites{};
    // Match the fully feathered underside on both charts so bilinear
    // samples do not fade out exactly at the shared edge.
    template<class Rim,class Colors>
    static void seal(const Rim& rim,const std::vector<unsigned char>& samples,
                     std::vector<float>& neck,Colors& colors){
        if(samples.size()!=neck.size()||colors.size()!=neck.size())return;
        for(auto& [i,n]:rim)if(size_t(i)<samples.size()&&samples[i]){
            if(n[1]<-.55f)neck[i]=1.f;
            colors[i][3]&=15;
        }
    }
    // Only the outer face uses these normals. The inside of the lip
    // has a different chart at exactly the same animated positions.
    void fit(ExternalRig& rig){
        if(rig.profile!="SEKAI")return;
        const ExternalPart* iris=nullptr;
        for(auto& p:rig.parts)if(EyeHighlight::classify(rig.profile,p.authoredName)==EyeHighlight::Layer::Iris)
            iris=&p;
        for(auto& p:rig.parts){
            if(FaceKey(p.meshName)!="face"||p.vertices.size()!=p.normals.size()||
               EyeHighlight::faceLine(p.authoredName)||EyeHighlight::classify(rig.profile,p.authoredName)!=EyeHighlight::Layer::None)continue;
            const RigMorph* open=nullptr;
            for(auto& m:p.morphs)if(m.name=="mouth_024"&&m.delta.size()==p.vertices.size())open=&m;
            if(!open)continue;
            RigPoint lip{};
            for(size_t i=0;i<p.vertices.size();i++){
                auto q=p.vertices[i];
                if(std::abs(q[0])<.006f&&open->delta[i][1]<-.002f&&q[2]>lip[2])lip=q;
            }
            if(lip[2]<.035f)continue;
            Charts charts(p);
            std::vector<unsigned char> outer(p.vertices.size());
            std::array<std::vector<int>,2> white;
            int found[2]{};
            for(auto& [id,indices]:charts.groups){
                RigPoint lo=p.vertices[id],hi=lo;
                bool anchor=false;
                float nz=0;
                std::map<RigPoint,int> fan;
                for(int i:indices){
                    auto q=p.vertices[i];
                    anchor|=q==lip;
                    for(int k=0;k<3;k++){lo[k]=std::min(lo[k],q[k]);hi[k]=std::max(hi[k],q[k]);}
                    nz+=p.normals[i][2];
                    if(iris&&q[1]>lip[1]+.02f)++fan[q];
                }
                if(anchor&&lo[0]<-.03f&&hi[0]>.03f&&hi[1]>lip[1]+.04f){
                    for(int i:indices)outer[i]=1;
                    continue;
                }
                // The separate eye white is a single fan behind each iris.
                // Reject lashes, socket walls, partial fans and ambiguous pairs.
                float width=hi[0]-lo[0];
                if(!iris||fan.size()<7||indices.size()!=3*(fan.size()-1)||
                   nz<.8f*indices.size()||lo[0]*hi[0]<=0||lo[2]<.018f||
                   width<.026f||width>.065f||lo[1]<lip[1]+.02f)continue;
                auto center=std::max_element(fan.begin(),fan.end(),[](auto& a,auto& b){return a.second<b.second;});
                if(size_t(center->second)*3!=indices.size())continue;
                int side=lo[0]>0;
                if(std::none_of(iris->vertices.begin(),iris->vertices.end(),[&](auto q){
                    return q[0]>lo[0]&&q[0]<hi[0]&&q[1]>lo[1]&&q[1]<hi[1]&&q[2]>center->first[2];
                }))continue;
                ++found[side];white[side]=indices;
            }
            if(std::none_of(outer.begin(),outer.end(),[](auto a){return a!=0;}))continue;
            std::vector<unsigned char> edge(outer.size());
            for(size_t i=0;i<outer.size();i++)if(outer[i]){
                auto q=p.vertices[i],d=open->delta[i];
                if(std::abs(q[0])>.022f||std::abs(q[1]-lip[1])>.012f||q[2]<lip[2]-.018f||
                   p.normals[i][2]>=0||std::abs(d[0])+std::abs(d[1])+std::abs(d[2])<.0002f)continue;
                edge[i]=1;
                // Leave the original UV ink and all signed mouth deltas intact.
                // The sampled native light will refine this forward normal.
                float x=10.f*q[0];
                p.normals[i]={x,-.23f,std::sqrt(1-x*x-.23f*.23f)};
                ++lipNormals;
            }
            for(size_t k=0;k<p.triangles.size();k+=3){
                int a=p.triangles[k],b=p.triangles[k+1],c=p.triangles[k+2];
                if(!edge[a]&&!edge[b]&&!edge[c])continue;
                auto u=p.vertices[b],v=p.vertices[c];
                for(int j=0;j<3;++j){u[j]-=p.vertices[a][j];v[j]-=p.vertices[a][j];}
                float z=u[0]*v[1]-v[0]*u[1];
                if(z< -1e-10f){
                    std::swap(p.triangles[k+1],p.triangles[k+2]);
                    ++lipFaces;
                }
            }
            if(found[0]!=1||found[1]!=1)continue;
            for(auto& indices:white){
                RigPoint center{};
                float lo=1,hi=-1;
                for(int i:indices){
                    auto q=p.vertices[i];lo=std::min(lo,q[0]);hi=std::max(hi,q[0]);
                    for(int k=0;k<2;k++)center[k]+=q[k]/float(indices.size());
                }
                // The lid moves in depth independently of the iris gaze.
                // Recess the white, not the iris or glint. Extend the outer
                // skirt for oblique views so moving it back opens no gap.
                for(int i:indices){
                    auto& q=p.vertices[i];
                    for(int k=0;k<2;k++)q[k]+=.10f*(q[k]-center[k]);
                    q[2]-=.068f*(hi-lo);
                }
                ++whites;
            }
        }
    }
};
}
