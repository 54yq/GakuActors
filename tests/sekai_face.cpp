#include "ExternalSekaiFace.hpp"
#include "ExternalSekaiCuff.hpp"
#include <cassert>
#include <limits>
using namespace GakuActors;
using namespace GakuActors::SekaiFace;
using Values=std::map<std::string,float>;
static void near(float a,float b){assert(std::abs(a-b)<.0001f);}
static void testLipWinding(){
    ExternalRig rig;
    rig.profile="SEKAI";
    auto& p=rig.parts.emplace_back();
    p.meshName="Face";
    // Expanded FBX corners. The middle triangle faces into the mouth
    // and runs along both of its visible neighbours' directed edges.
    RigPoint a{0,0,.07f},b{0,.002f,.07f},c{.002f,0,.07f};
    p.vertices={a,b,{-.002f,0,.07f},a,b,c,b,c,{.002f,.002f,.07f}};
    p.triangles={0,1,2,3,4,5,6,7,8};
    for(auto v:p.vertices)p.uv.push_back({v[0],v[1]});
    p.normals.assign(9,{0,0,1});
    p.morphs.push_back({"BS_mouth.mouth_a",std::vector<RigPoint>(9,{0,-.005f,0})});
    auto unchanged=[&](ExternalRig trial){
        const auto before=trial.parts[0].triangles;
        assert(!repairLipWinding(trial)&&trial.parts[0].triangles==before);
    };
    for(auto profile:{"SCSP","PMX","UMA","CGSS","MLTD"}){
        auto other=rig;other.profile=profile;unchanged(other);
    }
    auto eye=rig;eye.parts[0].authoredName="mtl_chr_eye_00";unchanged(eye);
    auto drift=rig;drift.parts[0].morphs[0].delta[3][1]=-.00001f;unchanged(drift);
    auto seam=rig;seam.parts[0].uv[7][0]+=.1f;unchanged(seam);
    auto one=rig;one.parts[0].triangles.resize(6);unchanged(one);
    auto empty=rig;empty.parts[0].morphs.clear();unchanged(empty);
    auto before=p;
    assert(repairLipWinding(rig)==1);
    assert((p.triangles==std::vector<int>{0,1,2,3,5,4,6,7,8}));
    assert(p.vertices==before.vertices&&p.normals==before.normals&&p.uv==before.uv);
    assert(p.morphs[0].delta==before.morphs[0].delta);
    unchanged(rig);
}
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
static void testSekaiSurface(){
    ExternalRig rig;rig.profile="SEKAI";rig.parts.resize(2);
    auto& p=rig.parts[0];p.meshName="Face";
    auto& iris=rig.parts[1];iris.authoredName="mtl_chr_eye_00";
    iris.vertices={{.04f,1.36f,.061f},{-.04f,1.36f,.061f}};
    p.vertices={{0,1.3f,.075f},{-.04f,1.36f,.064f},{.04f,1.36f,.064f},
                {0,1.3f,.075f},{-.01f,1.301f,.063f},{.01f,1.301f,.063f}};
    p.triangles={0,1,2,3,4,5};
    p.uv.resize(6);p.uv[3]={.9f,.5f};
    for(int side:{-1,1}){
        // The FBX reader emits a separate corner for every triangle.
        auto ring=[&](int j){
            float angle=.78539816f*(j%8);
            return RigPoint{.04f*side+.02f*std::cos(angle),1.36f+.012f*std::sin(angle),.056f};
        };
        for(int j=0;j<8;j++){
            int base=int(p.vertices.size());
            p.vertices.push_back({.04f*side,1.36f,.053f});
            p.vertices.push_back(ring(j));p.vertices.push_back(ring(j+1));
            p.triangles.insert(p.triangles.end(),{base,base+1,base+2});
        }
    }
    p.uv.resize(p.vertices.size());
    p.normals.resize(p.vertices.size(),{0,0,1});
    p.normals[0]=p.normals[3]={0,0,-1};
    auto& open=p.morphs.emplace_back();
    open.name="mouth_024";open.delta.resize(p.vertices.size());
    open.delta[0]=open.delta[3]={0,-.004f,0};
    auto source=rig;
    SekaiFace::SurfaceFit fit;
    fit.fit(rig);
    assert(fit.lipNormals==1&&fit.lipFaces==1&&fit.whites==2);
    assert(p.normals[0][2]>.9f&&p.normals[3][2]==-1);
    assert(p.triangles[1]==2&&p.triangles[4]==4);
    assert(p.morphs[0].delta==source.parts[0].morphs[0].delta&&p.uv==source.parts[0].uv);
    assert(p.vertices[6][2]<source.parts[0].vertices[6][2]&&iris.vertices==source.parts[1].vertices);
    for(auto profile:{"SCSP","PMX","CGSS","MLTD","UMA"}){
        auto other=source;other.profile=profile;
        SekaiFace::SurfaceFit{}.fit(other);
        assert(other.parts[0].vertices==source.parts[0].vertices&&other.parts[0].normals==source.parts[0].normals);
    }
    auto single=source;single.parts[1].vertices.pop_back();
    SekaiFace::SurfaceFit{}.fit(single);
    assert(single.parts[0].vertices==source.parts[0].vertices);

    ExternalPart neck=source.parts[0];neck.skin.resize(neck.vertices.size());
    for(auto& w:neck.skin)w.weight[0]=1;
    neck.skin[2].index[0]=1;
    RigPlan plan;plan.targets={"Neck","Spine2"};
    std::map<int,RigPoint> rim{{0,{0,-1,0}},{1,{0,0,1}}};
    std::vector<unsigned char> samples(neck.vertices.size());
    assert(extendNeck(neck,plan,rim,samples)==2);
    assert(samples[0]&&samples[1]&&!samples[2]&&!samples[3]);
    std::vector<float> shade(samples.size());
    std::vector<std::array<unsigned char,4>> colors(samples.size(),{0,0,0,63});
    SekaiFace::SurfaceFit::seal(rim,samples,shade,colors);
    assert(shade[0]==1&&shade[1]==0&&colors[0][3]==15&&colors[3][3]==63);
}
static void testSekaiCuff(){
    ExternalRig rig;rig.profile="SEKAI";
    auto& p=rig.parts.emplace_back();p.meshName="Body";
    RigPlan plan;plan.targets={"RightForeArm","RightHand","RightHandThumb3","RightHandIndex1"};
    std::map<std::string,RigPoint> pivots{
        {"RightHand",{.5f,1.f,0}},{"RightHandIndex1",{.57f,1.f,0}},
        {"RightHandThumb2",{.54f,.97f,.01f}},{"RightHandThumb3",{.56f,.96f,.02f}}};
    for(int side=0;side<2;side++){
        int offset=int(p.vertices.size());
        for(int i=0;i<12;i++){
            p.vertices.push_back({.49f+.007f*i,.98f+.002f*(i%2),.02f});
            p.uv.push_back({.04f*i,float(side)});
            RigWeight w{};w.index[0]=i<3?0:i<9?1:2;w.weight[0]=1;
            if(!i){w.index[1]=1;w.weight[0]=.6f;w.weight[1]=.4f;}
            p.skin.push_back(w);
            if(i>1)p.triangles.insert(p.triangles.end(),{offset,offset+i-1,offset+i});
        }
    }
    auto other=rig;other.profile="SCSP";
    assert(SekaiCuff::fit(other,plan,pivots)==0);
    other=rig;other.parts[0].skin[3].index[0]=3;
    assert(SekaiCuff::fit(other,plan,pivots)==0);
    assert(SekaiCuff::fit(rig,plan,pivots)==24);
    assert(p.vertices[0][1]<.98f&&p.vertices[11][1]<.982f);
    for(int i=0;i<12;i++){
        assert(p.vertices[i]==p.vertices[i+12]);
        const auto& w=p.skin[i];
        near(w.weight[0]+w.weight[1],1);
        assert(w.weight[0]>=w.weight[1]);
    }
}
int main(){
    testSekaiCuff();
    testSekaiSurface();
    testLipWinding();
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
