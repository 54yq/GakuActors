#pragma once
// Test adapter for both Actors offline replays. One call to hit per face
// in the existing independent thigh-triangle check. Never change a solver
// input, the original stdout JSON, its acceptance checks or the exit code.
namespace ReplayContact {
struct Tally {
    size_t index{}, body{};
    std::vector<size_t> hits;
    void record(bool crossed) {
        if(crossed)hits.push_back(index);
        ++index;
    }
};
using P=GakuActors::ExternalCloth::P;
struct Observer {
    Tally before,after;
    std::vector<P> last;
    void emit(const GakuActors::ExternalCloth& cloth,int frame,size_t sharp,size_t created,size_t flips,float stretch) {
        if(!before.body||!after.body||!before.index||before.index!=after.index)
            throw std::runtime_error("missing body or inconsistent panel count");
        double peak=0,step=0;
        size_t moved=0,jump=0;
        if(!last.empty()&&last.size()!=cloth.offset.size())throw std::runtime_error("changing panel count");
        for(size_t i=0;i<cloth.offset.size();++i){
            const auto& v=cloth.offset[i];
            double d=1000.*std::hypot(v[0],v[1],v[2]);
            if(!std::isfinite(d))throw std::runtime_error("nonfinite correction");
            if(d>0.001)++moved;
            peak=std::max(peak,d);
            if(last.empty())continue;
            d=1000.*std::hypot(v[0]-last[i][0],v[1]-last[i][1],v[2]-last[i][2]);
            if(d>step){step=d;jump=i;}
        }
        nlohmann::json data={{"frame",frame},{"faces",after.index},{"body",after.body},{"raw",before.hits},
            {"final",after.hits},{"sharp",sharp},{"created",created},{"flips",flips},{"stretch",stretch},
            {"points",cloth.offset.size()},{"moved",moved},{"peak",peak},{"step",step},{"node",jump}};
        std::cerr<<"@contact "<<data.dump()<<'\n';
        last=cloth.offset;
        before={};after={};
    }
};
}
