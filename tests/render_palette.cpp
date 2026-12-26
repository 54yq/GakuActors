#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ExternalRenderPalette.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#include <limits>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

using namespace GakuActors;

static RigPoint deform(const RigPoint& p,const RigWeight& w,const std::vector<RigMatrix>& bones){
    RigPoint out{};
    for(int k=0;k<4;++k)if(w.weight[k]>0){
        const auto& m=bones.at(w.index[k]);
        for(int r=0;r<3;++r)
            out[r]+=w.weight[k]*(m[r]*p[0]+m[r+4]*p[1]+m[r+8]*p[2]+m[r+12]);
    }
    return out;
}
static void check(const std::vector<RigPoint>& vertices,const std::vector<RigWeight>& input,
                  const std::vector<RigWeight>& render,const RenderBonePalette& palette){
    for(int frame=0;frame<16;++frame){
        std::vector<RigMatrix> all(palette.fullCount);
        for(size_t b=0;b<all.size();++b){
            float a=.03f*float(b)-.17f*float(frame);
            const auto c=std::cos(a),s=std::sin(a);
            all[b]={c,0,-s,0,0,1,0,0,s,0,c,0,float(b)*.015f,float(frame)*.07f,-a,1};
        }
        const auto local=palette.gather(all);
        for(size_t v=0;v<input.size();++v){
            assert(!std::memcmp(render[v].weight,input[v].weight,sizeof(input[v].weight)));
            for(int k=0;k<4;++k){
                const auto slot=render[v].index[k];
                if(input[v].weight[k]==0)assert(!slot);
                else assert(palette.source.at(slot)==input[v].index[k]);
            }
            auto p=vertices[v];p[1]+=float(frame)*.005f;
            const auto before=deform(p,input[v],all);
            const auto after=deform(p,render[v],local);
            assert(!std::memcmp(before.data(),after.data(),sizeof(before)));
        }
    }
}

int main(int argc,char** argv){
    RenderBonePalette palette;
    std::vector<RigWeight> input{{{.5f,.25f,.25f,0},{6,1,6,99}},{{1,0,0,0},{2,-1,0,0}}};
    auto weights=input;
    assert(palette.compact(8,weights));
    assert((palette.source==std::vector<int>{1,2,6}));
    check({{1,2,3},{-3,7,5}},input,weights,palette);
    bool caught=false;
    try{palette.gather(std::vector<RigMatrix>(7));}catch(const std::runtime_error&){caught=true;}
    assert(caught);
    auto reject=[&](std::vector<RigWeight> src,int n){
        auto copy=src;
        assert(!palette.compact(n,copy));
        assert(!palette.fullCount&&palette.source.empty());
        assert(copy.size()==src.size());
        if(!src.empty())assert(!std::memcmp(copy.data(),src.data(),sizeof(RigWeight)*src.size()));
    };
    reject({},4);reject(input,6);reject(input,513);
    reject({{{1},{-2}}},4);reject({{{0},{0}}},4);
    reject({{{.5f,.5f},{0,1}}},2);
    reject({{{-.1f,1.1f},{0,1}}},3);
    reject({{{std::numeric_limits<float>::quiet_NaN()},{1}}},8);
    reject({{{std::numeric_limits<float>::infinity()},{1}}},8);
    size_t parts=0,total=0,bones=0;
    if(argc==2&&std::string(argv[1])=="--stdin"){
        // Optional original NativeRigCaptureSetup data. Each input stream is
        // prefixed per part with two little-endian uint32 (bones,vertices).
        auto& in=std::cin;
#ifdef _WIN32
        _setmode(_fileno(stdin),_O_BINARY);
#endif
        assert(in);
        while(in.peek()!=EOF){
            unsigned int n{},v{};
            in.read(reinterpret_cast<char*>(&n),4);
            in.read(reinterpret_cast<char*>(&v),4);
            assert(in&&n&&n<=512&&v&&v<1000000);
            std::vector<RigPoint> points(v);
            std::vector<RigWeight> mesh(v);
            for(unsigned j=0;j<v;++j){
                in.read(reinterpret_cast<char*>(&points[j]),sizeof(RigPoint));
                in.read(reinterpret_cast<char*>(&mesh[j]),sizeof(RigWeight));
            }
            assert(in);
            auto render=mesh;
            assert(palette.compact(n,render));
            check(points,mesh,render,palette);
            ++parts;total+=v;bones+=palette.source.size();
        }
        assert(parts);
    }
    std::cout<<"PASS parts="<<parts<<" vertices="<<total<<" localSlots="<<bones
             <<" poses=16 checks="<<total*16<<" bitwiseEqual=1\n";
}
