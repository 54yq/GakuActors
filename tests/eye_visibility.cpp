#include "../src/ExternalEyeVisibility.hpp"
#include <cassert>
#include <limits>

using GakuActors::EyeVisibility::orient;
using Points=std::vector<std::array<float,3>>;

int main(){
    // Mixed winding mimics an iris and the return lip of a sculpted sclera.
    const Points p={{0,0,.05f},{1,0,.06f},{1,1,.05f},{0,1,.04f}};
    const std::vector<int> original={0,1,2,0,3,2,3,3,3};
    auto sheet=orient(p,original);
    assert(sheet.valid&&sheet.flipped==1);
    assert((sheet.indices==std::vector<int>{0,1,2,0,2,3,3,3,3}));
    assert(original[4]==3&&original[5]==2);
    // A camera behind the head and the reflected front view share one mesh.
    auto visible=[&](float viewZ){
        int n=0;
        for(std::size_t t=0;t<sheet.indices.size();t+=3){
            auto a=p[sheet.indices[t]],b=p[sheet.indices[t+1]],c=p[sheet.indices[t+2]];
            float z=(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);
            if(z*viewZ>0)++n;
        }
        return n;
    };
    assert(visible(-1)==0&&visible(1)==2);
    auto unchanged=orient(p,sheet.indices);
    assert(unchanged.valid&&!unchanged.flipped&&unchanged.indices.empty());
    assert(!orient(p,{}).valid&&!orient(p,{0,1}).valid);
    assert(!orient(p,{0,0,0}).valid&&!orient(p,{0,1,-1}).valid);
    assert(!orient(p,{0,2,1,0,3,4}).valid);
    auto invalid=p;
    invalid[2][1]=std::numeric_limits<float>::quiet_NaN();
    assert(!orient(invalid,{0,1,2}).valid);
}
