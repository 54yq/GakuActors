#pragma once
#include <algorithm>
#include <array>

namespace GakuActors {
// Coarse upper envelope of the interpolated support at both ends and
// every intermediate ring. Only reject. The exact narrow phase is unchanged.
template<int Height,int Axes,int Stride=8>
struct ExternalSkirtEnvelope {
    static constexpr int Count=(Height+Stride-1)/Stride;
    using Row=std::array<float,Axes>;
    Row high[Count][Count];
    template<class Hull> void prepare(const Hull& hull){
        for(int g=0;g<Count;++g){
            auto& dest=high[g][g];
            int begin=g*Stride,end=std::min(Height,begin+Stride);
            dest=hull[begin].support;
            for(int j=begin;j<end;++j){
                auto u=j,v=std::min(Height-1,j+1);
                for(int k=0;k<Axes;++k){
                    auto a=hull[u].support[k],b=hull[v].support[k];
                    // Include the rounded lerp at weight 1. Even though
                    // a+(b-a) is algebraically b, it can round higher.
                    dest[k]=std::max(dest[k],std::max(b,a+(b-a)));
                }
            }
            for(int i=0;i<g;++i)for(int k=0;k<Axes;++k)
                high[g][i][k]=std::max(high[g-1][i][k],dest[k]);
        }
    }
    bool clear(int lo,int hi,int k,float depth)const{
        return high[hi/Stride][lo/Stride][k]<=depth;
    }
};
}

#if defined(_M_X64) || defined(__SSE2__)
#include <xmmintrin.h>

namespace GakuActors {
// Four adjacent directions share the same interpolated leg rings. Keep
// projection products in x/y/z order and break ties at the first axis.
template<size_t N>struct ExternalSkirtSupport {
    using Point=std::array<float,3>;
    static_assert(N%4==0);
    struct Group {
        __m128 x,y,z;
        __m128 project(Point p)const{
            auto xy=_mm_add_ps(_mm_mul_ps(x,_mm_set1_ps(p[0])),_mm_mul_ps(y,_mm_set1_ps(p[1])));
            return _mm_add_ps(xy,_mm_mul_ps(z,_mm_set1_ps(p[2])));
        }
    };
    using Axes=std::array<Point,N>;
    static auto groups(const Axes& dirs){
        std::array<Group,N/4> out;
        for(size_t k=0;k<N;k+=4){
            auto lane=[&](int i){return _mm_set_ps(dirs[k+3][i],dirs[k+2][i],dirs[k+1][i],dirs[k][i]);};
            out[k/4]={lane(0),lane(1),lane(2)};
        }
        return out;
    }
    const Axes& normals;
    std::array<Group,N/4> axes;
    explicit ExternalSkirtSupport(const Axes& input):normals(input),axes(groups(input)){}
    struct End {
        const float *a,*b;
        float weight;
        bool valid;
        template<class Rows> End(const Rows& rows,float height){
            auto u=size_t(height),v=std::min(u+1,rows.size()-1);
            a=rows[u].support.data();b=rows[v].support.data();
            weight=height-float(u);valid=rows[u].valid&&rows[v].valid;
        }
        template<bool Local> __m128 sample(int k)const{
            auto x=_mm_loadu_ps(a+k),y=_mm_loadu_ps(b+k),top=_mm_max_ps(y,x);
            if(!valid)return top;
            auto z=_mm_add_ps(x,_mm_mul_ps(_mm_set1_ps(weight),_mm_sub_ps(y,x)));
            if constexpr(Local)z=_mm_add_ps(z,_mm_mul_ps(_mm_set1_ps(.20f),_mm_sub_ps(top,z)));
            return z;
        }
    };
    struct Result {int axis=-1,clear=-1;float plane=0,sum=0;Point gradient{};};
    template<bool Local,class Rows>
    Result scan(const Rows& rows,float lo,float hi,const Point (&p)[3],Point radial,
                const Axes& directions,float margin,float scale)const{
        Result out;
        float best=1.e6f;
        End low(rows,lo),high(rows,hi);
        int first=int(lo)+1,last=int(hi)+(hi>float(int(hi)));
        auto pad=_mm_set1_ps(margin*scale);
        for(int k=0;k<int(N);k+=4){
            auto limit=_mm_max_ps(high.sample<Local>(k),low.sample<Local>(k));
            for(int j=first;j<last;++j)limit=_mm_max_ps(_mm_loadu_ps(rows[j].support.data()+k),limit);
            auto bound=_mm_add_ps(limit,pad);
            const auto& g=axes[k/4];
            auto nearDepth=_mm_min_ps(g.project(p[2]),_mm_min_ps(g.project(p[1]),g.project(p[0])));
            auto gap=_mm_sub_ps(bound,nearDepth);
            int clear=_mm_movemask_ps(_mm_cmple_ps(gap,_mm_setzero_ps()));
            if(clear){
                out.axis=-1;
                out.clear=k+((clear&1)?0:(clear&2)?1:(clear&4)?2:3);
                return out;
            }
            alignas(16) float planes[4],gaps[4];
            _mm_store_ps(planes,bound);_mm_store_ps(gaps,gap);
            for(int j=0;j<4;++j){
                auto i=k+j;const auto& d=directions[i];
                float align=radial[0]*d[0]+radial[1]*d[1]+radial[2]*d[2];
                if(align<.1f)continue;
                float cost=gaps[j]/(.4f+.6f*align);
                if(cost<best){best=cost;out.axis=i;out.plane=planes[j];}
                if constexpr(!Local){
                    float w=align/(.005f*scale+cost);w*=w;w*=w;
                    for(int c=0;c<3;++c)out.gradient[c]+=normals[i][c]*w;
                    out.sum+=w;
                }
            }
        }
        return out;
    }
};
} // namespace GakuActors
#endif
