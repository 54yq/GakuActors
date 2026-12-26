// With no arguments, exercise synthetic hierarchies. For a native comparison,
// pass the PMX path, the keys/MMDExport directory and the MMDBridge directory.
#include "PmxMotion.hpp"
#include <nlohmann/json.hpp>
#include <iostream>

using namespace GakuActors;
using namespace GakuActors::pmx_model;
using Json=nlohmann::json;

static void require(bool ok,const char* what){
    if(!ok)throw std::runtime_error(what);
}
static RigMatrix quaternion(float x,float y,float z,float w){
    return {1-2*(y*y+z*z),2*(x*y+z*w),2*(x*z-y*w),0,
            2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w),0,
            2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y),0,0,0,0,1};
}
static void controls(){
    SourceTables tab;
    tab.pivots={{2,1,0},{1,1,0},{0,0,0},{2,1,0}};
    tab.parents={1,2,-1,2};
    tab.grants.resize(4);
    auto unit=quaternion(0,0,0,1);
    auto turn=unit;
    turn[0]=turn[5]=0;turn[1]=1;turn[4]=-1;
    auto move=unit;move[12]=3;
    auto p=pose(tab,{{1,turn},{2,move}});
    require(p.skin[0]==p.skin[1],"idle child lost parent motion");
    RigWeight w{};w.weight[0]=1;
    require(p.deform({2,1,0},w)==RigPoint{4,2,0},"source pivot or parent translation");
    auto translated=pose(tab,{{0,move},{1,turn}});
    require(translated.deform({2,1,0},w)==RigPoint{1,5,0},"local translation");
    w.index[1]=2;w.weight[0]=.75f;w.weight[1]=.25f;
    require(p.deform({2,1,0},w)==RigPoint{4.25f,1.75f,0},"BDEF order");
    tab.grants[0]={3,.5f,0x200};
    tab.grants[3]={2,.5f,0x200};
    require(pose(tab,{{2,move}}).skin[0][12]==3.75f,"forward grant chain");
    tab.grants[3]={1,.5f,0x100};
    auto half=pose(tab,{{1,turn}}).skin[3];
    require(std::abs(half[0]-std::sqrt(.5f))<1.e-6f&&half[1]>0,"half rotation");
    auto rejected=[&](){
        try{(void)pose(tab,{});}catch(const std::runtime_error&){return true;}
        return false;
    };
    tab.grants[3]={0,.5f,0x100};
    require(rejected(),"grant cycle accepted");
    tab.grants.clear();tab.parents[2]=0;
    require(rejected(),"parent cycle accepted");
    tab.parents[2]=4;
    require(rejected(),"invalid parent accepted");
}

int wmain(int argc,wchar_t** argv)try{
    controls();
    if(argc==1)return 0;
    if(argc!=4)return 2;
    fs::path frames=argv[2],direct=argv[3];
    SourceTables tab;
    TextureBudget budget;
    ExternalRig raw;
    readMesh(argv[1],nullptr,budget,&tab,&raw,nullptr,true);
    if(tab.pivots.empty())tab.pivots=raw.origins;
    require(tab.pivots==raw.origins&&!tab.skinTypes[3]&&!tab.skinTypes[4],"expected raw BDEF input");
    auto keys=Json::parse(std::ifstream(frames/"keys.json"));
    size_t matrices=0,corners=0,vertices=0,skinErrors=0,worldErrors=0,vertexErrors=0;
    auto length=1+*std::max_element(tab.faceIndices.begin(),tab.faceIndices.end());
    for(size_t n=0;n<keys.size();++n){
        const auto& key=keys[n];
        require(key.at("frame")==n,"frame order");
        std::map<int,RigMatrix> local;
        for(auto& [s,q]:key.at("bones").items()){
            auto a=q.get<std::array<float,4>>();
            local.emplace(std::stoi(s),quaternion(a[0],a[1],a[2],a[3]));
        }
        std::map<int,float> active;
        for(auto& [s,v]:key.at("morphs").items())active.emplace(std::stoi(s),v.get<float>());
        const auto result=pose(tab,local);
        std::vector<RigPoint> points(length);
        std::vector<bool> seen(length);
        size_t count=0;
        for(size_t k=0;k<raw.parts.size();++k){
            auto& part=raw.parts[k];auto& ids=tab.sourceIndices.at(k);
            require(ids.size()==part.vertices.size(),"source layout");
            std::vector<std::pair<const RigMorph*,float>> morphs;
            for(auto& morph:part.morphs){
                int id=tab.channelSource.at(morph.name);
                if(active.count(id)&&active[id]!=0)morphs.emplace_back(&morph,active[id]);
            }
            for(size_t j=0;j<ids.size();++j){
                auto v=part.vertices[j];
                for(auto [m,w]:morphs)for(int c=0;c<3;++c)v[c]+=m->delta.at(j)[c]*w;
                auto y=result.deform(v,part.skin.at(j));
                auto id=ids[j];
                if(seen.at(id))require(!std::memcmp(points[id].data(),y.data(),sizeof(y)),"split source vertex");
                points[id]=y;seen[id]=true;
                ++count;
            }
        }
        require(count==tab.faceIndices.size(),"corner count");
        corners+=count;
        // The solver has finished. Neither reference file is an input to pose().
        std::ifstream stream(frames/(std::to_string(n)+".txt"));
        float time;size_t bones,morphs,materials;
        require(bool(stream>>time>>bones>>morphs>>materials)&&bones==result.skin.size()&&
                std::abs(time*30-n)<.001f,"reference header");
        std::vector<RigMatrix> observed(bones);
        for(auto& m:observed)for(float& x:m)require(bool(stream>>x)&&std::isfinite(x),"rotation input");
        BdefPose exported(tab.pivots,tab.parents,observed);
        for(size_t i=0;i<bones;++i){
            auto m=result.skin[i];
            if(std::memcmp(m.data(),exported.skin[i].data(),sizeof(m))){
                if(skinErrors<2)for(int j=0;j<16;++j)
                    if(std::memcmp(&m[j],&exported.skin[i][j],sizeof(float)))
                        std::cerr<<"frame "<<n<<" joint "<<i<<" component "<<j<<": "<<std::hexfloat
                                 <<m[j]<<" vs "<<exported.skin[i][j]<<std::defaultfloat<<"\n";
                ++skinErrors;
            }
            const auto& v=tab.pivots[i];
            for(int c=0;c<3;++c)m[12+c]=(v[0]*m[c]+v[1]*m[c+4])+(v[2]*m[c+8]+m[c+12]);
            if(std::memcmp(m.data(),observed[i].data(),sizeof(m)))++worldErrors;
            ++matrices;
        }
        std::ifstream file(direct/(std::to_string(n+1)+"-0.xyz"),std::ios::binary);
        std::vector<RigPoint> expected(points.size());
        require(file.read(reinterpret_cast<char*>(expected.data()),expected.size()*sizeof(RigPoint))&&
                file.peek()==EOF,"bridge vertex count");
        for(size_t i=0;i<points.size();++i)if(seen[i]){
            if(std::memcmp(expected[i].data(),points[i].data(),sizeof(RigPoint)))++vertexErrors;
            ++vertices;
        }
    }
    std::cout<<"frames="<<keys.size()<<" matrices="<<matrices<<" vertices="<<vertices<<" corners="<<corners
             <<" skinErrors="<<skinErrors<<" worldErrors="<<worldErrors<<" vertexErrors="<<vertexErrors<<"\n";
    return !keys.empty()&&!vertexErrors&&!skinErrors&&!worldErrors?0:1;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
