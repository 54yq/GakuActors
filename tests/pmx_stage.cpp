#include "PmxSkin.hpp"
#include <iostream>
using namespace GakuActors;
using namespace GakuActors::pmx_model;
using C=ExternalCloth;
using V=RigPoint;
using M=RigMatrix;
static void require(bool pass,const char* why){
    if(!pass)throw std::runtime_error(why);
}
static void proportionTest(){
    using S=ExternalProportion;
    auto near=[](float a,float b){return std::abs(a-b)<.00001f;};
    Stage stage;
    stage.hips=0;
    stage.native.resize(5);
    stage.pivots={{0,1.25f,0},{0,1.64f,0},{0,2,0},{-.1f,.12f,0},{.1f,.12f,0}};
    stage.carrierPivots={{0,.93f,0},{0,1.22f,0},{0,1.5f,0},{-.09f,.10f,0},{.09f,.10f,0}};
    stage.parents={-1,0,1,0,0};stage.order={0,1,2,3,4};stage.joint=stage.order;
    stage.secondary.resize(5);
    std::map<std::string,int> keys{{"Hips",0},{"Spine",1},{"Head",2},{"LeftFoot",3},{"RightFoot",4}};
    stage.calibrate(keys);
    require(stage.displayScale==.75f&&stage.torso==1,"floor to head scale");
    require(S::fit({0,1,0},{0,.6f,0},{-.1f,.08f,0},{.1f,.08f,0},{0,1.5f,0})==1.5f,"short actor");
    require(S::fit({0,1.54f,0},{0,1,0},{-.1f,.1f,0},{.1f,.1f,0},{0,1.5f,0})==1.5f/1.54f,"small height correction");
    require(S::fit({0,2,0},{0,1,0},{-.1f,.8f,0},{.1f,.8f,0},{0,1.5f,0})==1,"unreliable floor");
    auto scale=[](float s){auto m=Stage::eye;m[0]=m[5]=m[10]=s;return m;};
    auto uneven=Stage::eye;uneven[5]=.94f;
    require(S::inherited(uneven,uneven,1,1)==1,"no limb stretch");
    require(S::inherited(scale(.2499999f),scale(.2499999f),1,1)==.25f,"lower bound matrix rounding");
    require(S::inherited(scale(4.000001f),scale(4.000001f),1,1)==4.f,"upper bound matrix rounding");
    require(S::inherited(scale(4.01f),scale(4.01f),1,1)==1,"reject invalid scale");
    require(S::inherited(scale(1.2f),Stage::eye,1,1)==1,"no single bone scale");
    require(S::inherited(scale(1.2f),scale(1.2f),1.2f,1)==1,"parent already scaled");
    require(near(S::inherited(scale(1.26f),scale(1.26f),1.2f,1),1.05f),"FBX proxies follow carrier once");
    float last=1;
    for(float f:{1.f,1.055125f,1.055125f,.95f,.97f,1.f}){
        M body=scale(f);
        body[12]=3;body[13]=.06f;body[14]=-2;
        last=S::inherited(body,body,1,last);
        require(near(last,f),"seek, pause and release");
        std::vector<M> pose;
        for(auto pivot:stage.carrierPivots)pose.push_back(Stage::rigid(S::local(body,last),pivot));
        auto p=stage.evaluate(pose,Stage::Input::Native);
        auto world=[&](int i){return C::mul(C::point(p[i],stage.pivots[i]),last*stage.displayScale);};
        auto head=world(2),foot=world(3);
        require(near(head[1],1.5f*f+.06f)&&near(head[0],3)&&near(foot[2],-2),"camera anchor and root motion");
        require(near(head[1]-foot[1],1.88f*f*.75f)&&near(foot[0],3-.1f*f*.75f),"uniform geometry");
        require(near(stage.evaluate(pose)[0][12],3/f),"raw pose playback stays in source units");
    }
    for(float height:{1.5f,1.44f,1.54f,1.4251f,1.4249f,1.5749f,1.5751f,1.50001f,1.49999f}){
        stage.pivots[2][1]=height;
        stage.calibrate(keys);
        require(stage.displayScale==1.5f/height,"same exact calibration in photography, Motion and Stage");
        for(float f:{.980374f,1.f,.980374f}){
            M body=scale(f);body[12]=2;body[13]=.06f;body[14]=-1;
            std::vector<M> pose;
            for(auto pivot:stage.carrierPivots)pose.push_back(Stage::rigid(S::local(body,f),pivot));
            auto skin=stage.evaluate(pose,Stage::Input::Native);
            auto world=[&](int i){return C::mul(C::point(skin[i],stage.pivots[i]),f*stage.displayScale);};
            auto head=world(2),foot=world(3);
            require(near(head[1],f*1.5f+.06f)&&near(head[0],2)&&near(foot[2],-1),"preserve root travel on Stage");
            require(near(head[1]-foot[1],(height-.12f)*f*stage.displayScale),"uniform head to foot length");
        }
    }
    require(S::fit({0,1.45f,0},{0,1,0},{-.1f,.8f,0},{.1f,.1f,0},{0,1.5f,0})==1,"unreliable floor");
    stage.joint[4]=-1;stage.calibrate(keys);
    require(stage.displayScale==1,"missing foot");
}
static void nativeRestTest(){
    Stage s;
    std::map<std::string,int> keys;
    auto bone=[&](std::string name,int parent,V pmx,V game){
        int i=int(keys.size());
        keys.emplace(name,i);s.order.push_back(i);s.parents.push_back(parent);
        s.joint.push_back(i);s.pivots.push_back(pmx);s.carrierPivots.push_back(game);
        s.secondary.push_back(name.ends_with("_S"));
        return i;
    };
    s.hips=bone("Hips",-1,{},{});
    int a=bone("LeftArm",0,{0,1,0},{0,1,0});
    int twist=bone("LeftArm_Roll_H",a,{-.3f,.6f,0},{-.2f,1,0});
    int e=bone("LeftForeArm",twist,{-.6f,.2f,0},{-.4f,1,0});
    int w=bone("LeftHand",e,{-1.2f,-.6f,0},{-.7f,1,0});
    int finger=bone("LeftHandIndex1",w,{-1.26f,-.68f,0},{-.8f,1,0});
    int sleeve=bone("LeftArmSleeve1_S",a,{.1f,1,0},{.2f,1,0});
    int leg=bone("RightUpLeg",0,{},{});
    int knee=bone("RightLeg",leg,{.6f,-.8f,0},{0,-.4f,0});
    int foot=bone("RightFoot",knee,{1.2f,-1.6f,0},{0,-.8f,0});
    int toe=bone("RightToeBase",foot,{1.24f,-1.72f,.03f},{0,-.85f,.1f});
    s.native.resize(keys.size());
    s.calibrate(keys);
    std::vector<M> game(keys.size(),Stage::eye);
    const auto orig=game;
    require(s.evaluate(game)==game,"source PMX replay is uncalibrated");
    auto run=[&]{return s.evaluate(game,Stage::Input::Native);};
    auto near=[](V a,V b){auto v=C::sub(a,b);return C::dot(v,v)<1e-10f;};
    auto p=run();
    auto pos=[&](int j){return C::point(p[j],s.pivots[j]);};
    require(game==orig&&p[0]==Stage::eye,"native input and root untouched");
    require(near(pos(e),{-1,1,0})&&near(pos(w),{-2,1,0}),"A pose, twist and source length");
    require(near(pos(finger),{-2.1f,1,0}),"hand frame follows forearm");
    require(p[sleeve]==p[a],"idle sleeve has no added motion");
    require(near(pos(knee),{0,-1,0})&&near(pos(foot),{0,-2,0}),"native leg direction with source lengths");
    require(near(pos(toe),{0,-2.12f,.05f}),"shoe heading without heel pitch change");
    // A dynamic sleeve must retain its input displacement relative to the arm.
    game[sleeve][14]=.05f;p=run();
    require(near(C::sub(pos(sleeve),C::point(p[a],s.pivots[sleeve])),{0,0,.05f}),"sleeve displacement");
    M turn{1,0,0,0,0,0,1,0,0,-1,0,0,0,0,0,1};
    game.assign(keys.size(),turn);p=run();
    require(near(pos(w),{-2,0,1})&&near(pos(foot),{0,0,-2}),"bind rotation precedes motion");
    s.carrierPivots=s.pivots;
    s.carrierPivots[e][2]+=.01f;
    s.calibrate(keys);
    require(run()==s.evaluate(game),"near-matched chain stays identical");
    s.carrierPivots[e]=s.carrierPivots[a];
    s.carrierPivots[w]={0,1,1};
    s.calibrate(keys);
    require(run()==s.evaluate(game),"degenerate segment leaves the chain alone");
    s.carrierPivots[e]={0,0,1};s.joint[e]=-1;
    s.calibrate(keys);
    require(run()==s.evaluate(game),"missing source elbow skips calibration");
}
int main()try{
    proportionTest();
    nativeRestTest();
    {
        ExternalRig r;
        r.bones={"RightForeArm","SleeveRoot","袖","SleeveEnd","Hips","袖","袖"};
        SourceTables t;
        t.parents={-1,0,1,2,-1,4,6};
        t.dynamicBones={false,false,true,true,false,true,true};
        TargetRig carrier;
        carrier["RightForeArm"]={};
        carrier["RightForeArmSleeve1_S"]={};
        carrier["RightForeArmSleeve2_S"]={};
        auto mapped=Stage::sleeves(r,t,carrier);
        require(mapped.size()==2&&mapped.at(2)=="RightForeArmSleeve2_S"&&
                mapped.at(3)==mapped.at(2),"dynamic sleeve ancestry or endpoint");
        carrier.erase("RightForeArmSleeve1_S");
        require(Stage::sleeves(r,t,carrier).empty(),"missing chain root");
    }
    {
        // Reversing the exporter adds with two subtractions can round
        // onto a neighbour even when an exact forward solution exists.
        auto m=Stage::eye;
        m[8]=-1.f;
        m[12]=3.939600944519043f;
        RigPoint p{1.429024338722229f,0,3.083146333694458f};
        BdefPose w({p},{-1},{m});
        require(p[0]+(-p[2]+w.skin[0][12])==m[12],"PMX exact pivot rounding");
    }
    Stage stage;
    // Carriers have shorter upper arms and a different hip height. The
    // hands must follow the authored elbows and the shoulders, not the
    // translations from the short skeleton.
    stage.native.resize(5);
    stage.hips=0;
    stage.pivots={{0,1,0},{0,2,0},{1,2,0},{2,2,0},{0,3,0}};
    stage.carrierPivots={{0,.75f,0},{0,1.5f,0},{.25f,1.5f,0},{.5f,1.5f,0},{0,2,0}};
    stage.order={0,1,2,3,4};
    stage.joint=stage.order;
    stage.parents={-1,0,1,2,1};stage.secondary.resize(5);
    std::vector<M> in(5,Stage::eye);
    require(stage.evaluate(in)==in,"rest");
    M turn{0,1,0,0,-1,0,0,0,0,0,1,0,0,0,0,1};
    in[2]=in[3]=turn;
    in[2][12]=12;in[3][13]=-16;
    auto p=stage.evaluate(in);
    require(C::point(p[2],stage.pivots[2])==stage.pivots[2],"shoulder");
    require(C::point(p[3],stage.pivots[3])==V{1,3,0},"arm length");
    require(p[2]==p[3],"rigid chain");
    auto skew=turn;skew[1]=2;skew[5]=.5f;skew[10]=.25f;
    auto rigid=Stage::rigid(skew,stage.pivots[2]);
    require(Stage::rotation(rigid)==turn&&C::point(rigid,stage.pivots[2])==C::point(skew,stage.pivots[2]),"shear");
    Skin skin;
    skin.unit=1;skin.axis={1,1,1};skin.anchor={-1,-1,-1,-1,-1,4};
    skin.tab.parents=stage.parents;
    skin.tab.pivots=stage.pivots;
    skin.tab.authored.resize(1);
    skin.tab.positions={{2,2,0},{0,3,.125f}};
    skin.tab.sourceIndices={{0,1}};
    skin.tab.weights={{{.25f,.75f},{1,3}},{{1},{4}}};
    ExternalPart part;
    part.skin=skin.tab.weights;
    part.skin[1].index[0]=5;
    auto stream=skin.partition(0,part,{});
    auto draw=[&](){
        auto frame=skin.motion(stage,p);
        std::array<V,2> out;
        skin.draw(stream,frame,p,0,{}, {},out.data());
        return out;
    };
    p.push_back(p[4]);
    auto v=draw();
    require(v[0]==V{1.25f,2.75f,0}&&v[1]==skin.tab.positions[1],"authored mixed skin");
    p[5][12]=.03125f;
    require(draw()[1]==V{.03125f,3,.125f},"relative gaze");
    // A separate upper body branch needs its own local counter-rotation.
    skin.tab.parents[1]=-1;
    in.assign(5,Stage::eye);in[0]=turn;
    p=stage.evaluate(in);
    p.push_back(p[4]);
    auto moved=draw();
    require(moved[1]==C::point(p[4],skin.tab.positions[1]),"independent hip and spine");
    in.assign(5,Stage::translation({1,2,3}));
    p=stage.evaluate(in);
    p.push_back(p[4]);
    require(draw()[0]==V{3,4,3},"root translation once");
    std::cout<<"PMX stage controls passed\n";
    return 0;
}catch(const std::exception& ex){std::cerr<<ex.what()<<'\n';return 1;}
