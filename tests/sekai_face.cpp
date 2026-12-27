#include "ExternalSekaiFace.hpp"
#include <cassert>
#include <limits>
using namespace GakuActors;
using namespace GakuActors::SekaiFace;
using Values=std::map<std::string,float>;
static void near(float a,float b){assert(std::abs(a-b)<.0001f);}
static ExternalRig sample(){
    ExternalRig rig;
    rig.profile="SEKAI";
    auto& face=rig.parts.emplace_back();
    face.meshName="Face";face.vertices={{0,.1f,0}};
    for(auto name:{"BS_eye.eye_close","BS_eye.eye_nagomi","BS_eye.eye_wink_L","BS_eye.eye_wink_R",
                   "BS_eye.eye_close_L","BS_eye.eye_close_R","BS_mouth.mouth_a","BS_eyeblow.eyeblow_dw"})
        face.morphs.push_back({name,{{0,.01f,0}}});
    face.morphs.push_back({"BS_eye.eye_happy",{{0,0,0}}});
    for(auto mat:{"mtl_chr_eye_00","mtl_chr_ehl_00"}){
        auto& p=rig.parts.emplace_back();
        p.meshName="Face";p.authoredName=mat;
        for(float s:{-1.f,1.f})for(float y:{0.f,.01f,.02f})p.vertices.push_back({s*.04f,y,.07f});
        auto add=[&](const char* key,RigPoint v){
            p.morphs.push_back({key,std::vector<RigPoint>(p.vertices.size(),v)});
        };
        add("BS_look.look_left",{-.008f,0,0});
        add("BS_look.look_right",{.008f,0,0});
        add("BS_look.look_up",{0,.004f,0});
        add("BS_look.look_down",{0,-.005f,0});
        add("BS_eye.eye_scale",{0,-.01f,0});
        add("BS_eye.eye_close_L",{0,0,-.001f});
        add("BS_eye.eye_close_R",{0,0,-.001f});
    }
    return rig;
}
static void testClosedTracks(){
    ExternalRig rig;
    rig.profile="SEKAI";
    auto& p=rig.parts.emplace_back();
    p.meshName="Face";
    p.vertices={{-.014f,0,.075f},{0,0,.075f},{.014f,0,.075f}};
    auto add=[&](const char* key,RigPoint left,RigPoint right){
        p.morphs.push_back({key,{left,{0,.001f,0},right}});
    };
    for(auto key:{"mouth_a","mouth_i","mouth_u","mouth_e","mouth_o"})add(key,{},{});
    auto sparse=rig;
    auto brow=rig;
    auto& residual=brow.parts.front().morphs;
    residual.push_back({"eye_close",residual.front().delta});
    for(auto& m:residual)m.delta[1][1]=.000014f;
    residual.push_back({"eyeblow_up",{{0,.008f,0},{0,.008f,0},{0,.008f,0}}});
    assert(adapt(brow)==1&&residual.back().name=="brow_013");
    assert(residual.front().name=="mouth_a");
    auto fine=rig;
    fine.parts.front().morphs.front().delta[1][1]=.000014f;
    assert(adapt(fine)==5&&fine.parts.front().morphs.front().name=="mouth_024");
    add("mouth_thin",{.003f,-.0002f,0},{-.003f,-.0002f,0});
    add("mouth_spread",{-.003f,0,0},{.003f,0,0});
    add("mouth_happy",{0,.002f,0},{0,.002f,0});
    add("mouth_sad",{0,-.002f,0},{0,-.002f,0});
    adapt(rig);
    std::map<std::string,int> channels;
    for(int n=1;n<=33;++n)channels[NumberedRole("mouth",n)]=n;
    auto shape=[&](int n)->const RigMorph&{
        auto it=std::find_if(p.morphs.begin(),p.morphs.end(),[&](auto& m){return m.name==NumberedRole("mouth",n);});
        assert(it!=p.morphs.end());
        return *it;
    };
    for(int n:{2,5,6,14,16,31}){
        const auto& d=shape(n).delta;
        near(d[1][1],0);
        if(n==6||n==14){
            assert(d[0][0]>0&&d[2][0]<0);
            near(d[0][1],0);near(d[2][1],0);
        }
    }
    near(shape(14).delta[0][0],.003f);
    assert(shape(6).delta[0][0]<shape(14).delta[0][0]);
    assert(shape(2).delta[0][1]>0&&shape(5).delta[0][1]<0);
    // Incomplete exports must supply the close signal without adding a
    // visible target to a mesh with no artist-authored contraction/corner.
    adapt(sparse);
    assert(sparse.parts.front().morphs.size()==5);
    PmxSpeech speech;
    speech.bind(sparse,channels);
    Values current;
    LipTransition lip;
    lip.spanMs=60.f;lip.gap[24]=18.f;
    speech.update(current,[](int i){return i==24?5.f:0.f;});
    lip.update(current,0);
    assert(lip.after>.5f);
    speech.update(current,[](int i){return i==2?100.f:0.f;});
    LimitFaceGroups(current,true);
    lip.update(current,16.f);
    near(lip.after,0);
    assert(lip.emptyHolds==0);
}
int main(){
    testClosedTracks();
    for(auto name:{"UMA","CGSS","SCSP","MLTD","PMX","Humanoid"}){
        auto rig=sample();rig.profile=name;
        assert(!adapt(rig));
        Look g;
        assert(!g.fit(rig));
    }
    auto rig=sample();
    assert(adapt(rig)==26);
    auto& m=rig.parts[0].morphs;
    assert(m[0].name=="eye_001"&&m[1].name=="eye_003"&&m[2].name=="eye_005"&&m[3].name=="eye_004");
    assert(m[4].name=="eye_012"&&m[5].name=="eye_011"&&m[6].name=="mouth_024"&&m[7].name=="brow_014");
    assert(m[8].name=="BS_eye.eye_happy");
    Look g;
    assert(g.fit(rig));
    g.active=g.tracking=true;
    g.drive({.004f,-.0025f},{.004f,-.0025f},1);
    near(g.weight[0],0);near(g.weight[1],50);near(g.weight[2],50);near(g.weight[3],0);
    g.drive({-.008f,.004f},{-.008f,.004f},1);
    near(g.weight[0],50);near(g.weight[3],50);
    for(auto v:std::vector<Values>{
        {{"eye_001",100}},{{"eye_003",100}},{{"eye_001",64},{"eye_003",70},{"eye_004",40}},
        {{"eye_001",10},{"eye_003",45},{"eye_005",45}}}){
        v["iris_001"]=80;
        LimitFaceGroups(v,true);g.publish(v);
        near(v["ga_sekai_hide_l"],100);
        near(v["ga_sekai_lid_l"],0);
        near(v["iris_001"],0);
        near(v["ga_sekai_look_left"],0);
        for(size_t k=1;k<=2;++k){
            auto& p=rig.parts[k];
            auto moved=p.vertices;
            for(auto& shape:p.morphs)for(size_t i=0;i<3;++i)for(int j=0;j<3;++j)
                moved[i][j]+=shape.delta[i][j]*v[shape.name]*.01f;
            for(int i:{1,2})for(int j=0;j<3;++j)near(moved[0][j],moved[i][j]);
        }
    }
    Values wink{{"eye_004",100}};
    g.publish(wink);
    near(wink["ga_sekai_hide_r"],100);near(wink["ga_sekai_hide_l"],0);
    Values partly{{"eye_001",40}};
    g.publish(partly);
    near(partly["ga_sekai_hide_r"],0);near(partly["ga_sekai_lid_l"],40);
    g.drive({std::numeric_limits<float>::quiet_NaN(),0},{0,0},1);
    for(auto v:g.weight)near(v,0);
    rig.parts[1].morphs.erase(rig.parts[1].morphs.begin());
    assert(!g.fit(rig));
}
