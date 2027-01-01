#include "../src/ExternalCloth.hpp"
#include "../src/ExternalSkirtProxy.hpp"
#include <iostream>
#include <numeric>

using namespace GakuActors;
using Cloth=ExternalCloth;
using Proxy=ExternalSkirtProxy;
using Face=Proxy::Face;

static void check(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}

// Two three-point chains drive an open panel. Only roots and mids have weights.
static ExternalRig dress(){
    ExternalRig rig;
    rig.profile="SCSP";
    rig.bones={"Hips","LeftUpLeg","RightUpLeg","Skirt_L_A0","Skirt_L_A1","Skirt_L_Aend",
               "Skirt_R_A0","Skirt_R_A1","Skirt_R_Aend"};
    rig.parents={"","Hips","Hips","Hips","Skirt_L_A0","Skirt_L_A1","Hips","Skirt_R_A0","Skirt_R_A1"};
    rig.origins.resize(3);
    for(float x:{-.07f,.07f})for(float y:{-.10f,-.18f,-.26f})rig.origins.push_back({x,y,.10f});
    auto& panel=rig.parts.emplace_back();
    for(int row=0;row<9;++row)for(int col=0;col<9;++col){
        panel.vertices.push_back({-.14f+.035f*col,-.10f-.02f*row,.10f});
        panel.skin.push_back(RigWeight{{1},{(col<4?3:6)+(row>=3)}});
        if(!row||!col)continue;
        int i=row*9+col;
        panel.triangles.insert(panel.triangles.end(),{i-10,i-1,i,i-10,i,i-9});
    }
    auto& legs=rig.parts.emplace_back();
    for(float x:{-.095f,.095f})for(float z:{-.08f,.08f})for(int i=0;i<10;++i){
        legs.vertices.push_back({x,-.10f-.02f*i,z});
        legs.skin.push_back(RigWeight{{1},{x<0?1:2}});
    }
    return rig;
}

template<bool Contact>
static std::vector<size_t> sweep(Proxy& p,size_t start,size_t size){
    std::vector<size_t> indices;
    for(auto i=p.next<Contact>(start,size);i<size;i=p.next<Contact>(i+1,size))indices.push_back(i);
    return indices;
}

static void chainsAndMasks(){
    auto rig=dress();
    auto& panel=rig.parts[0];
    auto& v=panel.vertices;
    SkirtChains chains(rig);
    check(chains.count==6&&chains.links.size()==v.size(),"source chains or weights");
    for(auto& vertex:v)vertex[2]+=.007f;
    v[8]=v[0]; // Two different chains meet at the same fitted position.
    chains.fitted(rig);
    check(chains.nodes.at(v[0])==SkirtChains::none,"conflicting owners");
    for(unsigned row=0;row<3;++row){
        check(chains.nodes.at(v[row*36+2])==row,"left chain including tip");
        check(chains.nodes.at(v[row*36+6])==row+3,"right chain including tip");
    }
    std::vector<Cloth::Node> points;
    for(auto x:v)points.push_back({x,{}});
    std::vector<Face> faces(131,Face{1,2,3});
    faces[0]={0,4,5};
    faces[63]={0,37,38};
    faces[64]={0,73,74};
    faces[127]={0,6,7};
    faces[128]={0,39,76};
    faces[130]={0,40,41};
    Proxy proxy;
    proxy.prepare(chains,points,faces);
    check(proxy.mapped==130&&proxy.node[0]==3&&proxy.node[128]==SkirtChains::none,"face majority");
    proxy.reset();
    std::vector<size_t> all(faces.size());
    std::iota(all.begin(),all.end(),size_t{});
    check(sweep<true>(proxy,0,faces.size())==all&&sweep<false>(proxy,0,faces.size())==all,"initial masks");
    proxy.touch(faces[64]);
    check(sweep<true>(proxy,65,faces.size())==std::vector<size_t>{127,128,130},"same-pass seam wake");
    check(sweep<true>(proxy,0,faces.size())==std::vector<size_t>{0,63,64},"next-pass seam wake");
    check(sweep<false>(proxy,0,faces.size())==std::vector<size_t>{0,63,64,127,128,130},"independent strain mask");
    check(sweep<true>(proxy,0,faces.size()).empty(),"consumed contacts");
    proxy.reset();
    check(sweep<true>(proxy,0,faces.size())==all,"new pass resets masks");
    proxy.prepare(chains,points,{{0,39,76}});
    proxy.reset();
    check(!proxy.local&&proxy.node.empty()&&!proxy.mapped,"unmapped faces");
    rig.profile="PMX";
    SkirtChains other(rig);
    other.fitted(rig);
    proxy.prepare(other,points,faces);
    proxy.reset();
    check(!other.count&&!proxy.local&&sweep<true>(proxy,0,faces.size())==all,"non-SCSP fallback");
}

static void contactHistory(){
    const RigPoint up{.03f,-.065f,0},down{.03f,.065f,0};
    auto slide=Cloth::followContact(up,down,.15f,true);
    check(slide[0]==up[0]&&std::abs(slide[1]+.0455f)<1.e-6f,
          "reversing a slope applied the whole vertical slide");
    auto press=Cloth::followContact({},RigPoint{.12f,.06f,0},.15f,true);
    check(press[0]>.018f&&press[0]<=.035f&&std::abs(press[1]-.009f)<1.e-6f,
          "an approaching leg lost its response or boosted the vertical correction");
    // Body Y points down. A released cell can still share the grid
    // with a loaded neighbour, so the global release is insufficient.
    const RigPoint smallLift{0,-.004f,0};
    auto freed=Cloth::followContact(smallLift,{},.15f,true);
    check(freed[1]>-.0034f&&freed[1]<-.0021f,"failed to release local lift gradually");
    auto settling=smallLift;
    for(int i=0;i<4;++i)settling=Cloth::followContact(settling,{},.15f,true);
    check(settling[1]>-.001f&&settling[1]<0,"stale lift remained above a millimetre");
    auto loaded=Cloth::followContact(smallLift,smallLift,.15f,true);
    check(loaded==smallLift,"weakened sustained knee support");
    auto lower=Cloth::followContact({0,.004f,0},{},.15f,true);
    check(std::abs(lower[1]-.0034f)<1.e-7f,"changed downward drape");
    auto moving=Cloth::followContact(smallLift,{},.65f,true);
    check(std::abs(moving[1]+.0014f)<1.e-7f,"slowed fast release");
    auto guard=Cloth::followContact({.004f,-.003f,.002f},{},.15f,true);
    check(std::abs(guard[0]-.0034f)<1.e-7f&&std::abs(guard[2]-.0017f)<1.e-7f,
          "altered horizontal leg support");
    Cloth clear;
    clear.lastField={{.0005f,0,0}};
    check(!clear.releaseResponse(.15f),"kept a submillimetre release alive");
    clear.lastField.push_back({.01f,0,0});
    check(clear.releaseResponse(.15f)==.5f,"small clear field snapped or remained active");
    clear.lastField.push_back({.03f,0,0});
    check(std::abs(clear.releaseResponse(.15f)-.25f)<1.e-6f,"overstepped a larger release");
    check(clear.releaseResponse(.65f)==.65f,"delayed an actively moving carrier");
    auto direct=Cloth::followContact(up,down,.15f,false);
    check(std::abs(direct[1]-down[1])<1.e-6f,"changed the legacy contact path");
    for(float scale:{.5f,1.f,2.f}){
        Cloth c;
        c.scale=scale;
        for(int j=3;j<=7;++j){
            c.hull[j].valid=true;
            c.hull[j].support.fill(.08f*scale);
        }
        c.hull[5].support[2]=.16f*scale;
        c.hull[1].valid=true;
        c.bridgeSupport();
        for(int j=3;j<=7;++j)
            check(std::abs(c.hull[j].support[2]/scale-(.16f-.02f*std::abs(j-5)))<1.e-6f
                  &&c.hull[j].support[3]==.08f*scale,"lost support or spread it across axes");
        check(!c.hull[2].valid&&c.hull[1].support[2]==0,"extended through an empty ring");
    }
}

static void compareSolvers(){
    auto rig=dress();
    SkirtChains chains(rig);
    RigPlan plan;
    const RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    plan.targets={"Hips","LeftUpLeg","RightUpLeg"};
    plan.bones.assign(3,TargetBone{identity});
    // Simulate fitting to a carrier with no skirt bones.
    auto& panel=rig.parts[0];
    panel.skin.assign(panel.vertices.size(),RigWeight{{1},{0}});
    plan.panels.insert(panel.vertices.begin(),panel.vertices.end());
    chains.fitted(rig);
    Cloth dense;
    dense.prepare(rig,plan);
    dense.continuous=true;
    dense.skin.assign(3,identity);
    auto sparse=dense;
    auto& proxy=sparse.proxy;
    proxy.prepare(chains,sparse.cloth,sparse.faces);
    check(proxy.mapped&&sparse.faces.size()==128,"synthetic skirt mapping");
    // An intentionally poor initial separating axis must not steer the projection.
    std::fill(proxy.axis.begin(),proxy.axis.end(),18);
    bool corrected=false;
    for(float step:{0.f,.045f,.07f,-.06f,.02f,0.f}){
        dense.skin[1][14]=std::max(step,0.f);
        dense.skin[2][14]=std::max(-step,0.f);
        sparse.skin=dense.skin;
        dense.solve();
        sparse.solve();
        corrected|=dense.contacts!=0;
        check(dense.contacts==sparse.contacts&&dense.offset.size()==sparse.offset.size()&&
              !std::memcmp(dense.offset.data(),sparse.offset.data(),dense.offset.size()*sizeof(RigPoint)),
              "sparse projection changed offsets");
        check(dense.lastField==sparse.lastField&&dense.lastBody==sparse.lastBody&&
              dense.lastResidual==sparse.lastResidual,"different motion history");
    }
    check(corrected&&proxy.visits>0&&proxy.visits<=proxy.possible,"contact sweeps did not run");

    auto peak=[](const Cloth& c){
        float p=0;
        for(auto v:c.offset)p=std::max(p,Cloth::dot(v,v));
        return std::sqrt(p);
    };
    dense.resetHistory();
    dense.skin[1][14]=.07f;
    dense.solve();
    auto lift=peak(dense);
    check(lift>.02f&&!dense.lastResidual.empty(),"no active contact to release");
    auto wake=dense;
    dense.skin[1][14]=0;
    dense.solve();
    check(peak(dense)>0&&peak(dense)<lift,"lost the last contact in a single frame");
    for(int i=0;i<64;++i)dense.solve();
    check(!peak(dense)&&dense.lastResidual.empty()&&dense.lastField.empty(),"free skirt never settled");
    wake.resetHistory();
    check(wake.lastField.empty()&&wake.lastBody.empty()&&wake.lastResidual.empty(),"retained a hidden pose");
    wake.skin=dense.skin;
    wake.solve();
    check(wake.offset==dense.offset,"wake applied the last pose to a new frame");
}

int main(){
    chainsAndMasks();
    contactHistory();
    compareSolvers();
    std::cout<<"Skirt proxy tests passed.\n";
}
