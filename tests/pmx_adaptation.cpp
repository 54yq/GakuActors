#include "ExternalPmx.hpp"
#include "PmxBdef.hpp"
#include "ExternalLiveFace.hpp"
#include "ExternalLiveSurface.hpp"
#include "ExternalOutline.hpp"
#include "PmxArmFit.hpp"
#include "ExternalShoulderFit.hpp"
#include "PmxSourcePose.hpp"
#include "ExternalCloth.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
#include <iostream>

using namespace GakuActors;
using namespace GakuActors::pmx_model;
using Json=nlohmann::json;
static void shoulderControls(){
    for(float sign:{-1.f,1.f}){
        std::string side=sign<0?"Left":"Right";
        auto arm=side+"Arm",roll=arm+"_Roll_H",clavicle=side+"Shoulder";
        PmxArmFit::Joints rest={{arm,{sign*.11f,0,0}},{side+"ForeArm",{sign*.11f,-.2f,0}},
            {side+"Hand",{sign*.11f,-.4f,0}}};
        PmxArmFit::Joints target={{arm,{sign*.11f,0,0}},{side+"ForeArm",{sign*.31f,0,0}},
            {side+"Hand",{sign*.51f,0,0}},{clavicle,{sign*.02f,0,0}}};
        ExternalRig rig;rig.profile="PMX";rig.bones={arm,roll,clavicle,"Spine2"};
        ExternalPart part;part.vertices={{sign*.13f,0,0},{sign*.14f,0,0},{sign*.13f,.01f,0}};
        part.triangles={0,1,2};part.normals.assign(3,{0,0,1});part.skin.resize(3);
        for(auto& w:part.skin){
            w.index[0]=0;w.weight[0]=.9f;
            w.index[1]=2;w.weight[1]=.1f;
        }
        // A weighted cap above the pivot follows the arm, while the
        // same weight at the neckline must not rotate into the chest.
        PmxArmFit fit(rig,rest,target);
        RigPoint cap{sign*.11f,.02f,0},body=cap;
        auto identity=[](RigPoint v){return v;};
        assert(fit.apply(part,0,cap,body,identity));
        assert(sign*body[0]>.09f&&sign*body[0]<.10f&&body[1]>0&&body[1]<.01f);
        RigPoint neck{0,.02f,0};body=neck;
        assert(fit.apply(part,0,neck,body,identity)&&body==neck);
        std::map<std::string,int> ids={{arm,0},{roll,1},{clavicle,2},{"Spine2",3}};
        for(std::string profile:{"PMX","FBX"}){
            rig.profile=profile;rig.parts={part};
            FitShoulderBand(rig,ids,target);
            auto& w=rig.parts.front().skin.front();
            float total=0,upper=0,twist=0;
            for(int i=0;i<4;++i){
                total+=w.weight[i];
                if(w.index[i]<=1)upper+=w.weight[i];
                if(w.index[i]==1)twist+=w.weight[i];
            }
            assert(std::abs(total-1)<1.e-6f&&twist>0);
            assert((std::abs(upper-.9f)<1.e-6f)==(profile=="PMX"));
        }
    }
}
static void bodyMasks(){
    ExternalPart base,top;
    base.texture="arm.png";top.texture="layer.png";top.authoredName="skin";
    base.vertices={{0,0,0},{1,0,0},{0,1,0},{0,1,0},{1,0,0},{1,1,0}};
    top.vertices={{1,0,0},{1,1,0},{0,1,0}};
    for(auto p:{&base,&top})for(auto v:p->vertices){
        p->normals.push_back({0,0,1});p->uv.push_back({v[0],v[1]});
        p->skin.emplace_back().weight[0]=1;
    }
    // A skin overlay can be a subset of either a fabric or a skin atlas.
    assert(bodyMaskCandidate(base,top));
    base.authoredName="arms";
    auto route=Outline::route(nullptr,false,bodyMaskCandidate(base,top));
    assert(route.probe&&!route.cutout(false));
    unsigned char pixels[]={230,211,213,255,0,0,0,0,0,0,0,0,230,211,213,255};
    assert(route.cutout(HasCoverageMask(pixels,4)));
    assert(PadCutoutEdges(pixels,2,2)==2);
    assert(pixels[4]==230&&pixels[7]==0&&pixels[11]==0&&pixels[15]==255);
    auto changed=top;changed.skin[1].index[0]=1;assert(!bodyMaskCandidate(base,changed));
    changed=top;changed.uv[1][1]=.5f;assert(!bodyMaskCandidate(base,changed));
    changed=top;changed.normals[1][2]=-1;assert(!bodyMaskCandidate(base,changed));
    changed=top;changed.vertices[1][2]=.01f;assert(!bodyMaskCandidate(base,changed));
    changed=top;changed.morphs.emplace_back();assert(!bodyMaskCandidate(base,changed));
    changed=top;changed.pmxSurface=Surface::Hair;assert(!bodyMaskCandidate(base,changed));
    changed=top;changed.texture=base.texture;assert(!bodyMaskCandidate(base,changed));
    changed=top;changed.diffuse[3]=.5f;assert(!bodyMaskCandidate(base,changed));
}
static void controls(){
    bodyMasks();
    shoulderControls();
    {
        RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        RigMatrix moved=identity;
        moved[12]=1.125f;moved[13]=1.5f;moved[14]=4;
        BdefPose pose({{1,2,3},{0,0,0}},{1,-1},{moved,identity});
        assert(pose.translations==1&&pose.inherited==0);
        RigWeight weight{};weight.weight[0]=1;
        assert((pose.deform({0,0,0},weight)==RigPoint{.125f,-.5f,1}));
        bool rejected=false;
        try{BdefPose cycle({{},{ }},{1,0},{identity,identity});}
        catch(const std::runtime_error&){rejected=true;}
        assert(rejected);
    }
    std::vector<std::string> aliases={"left-fore_arm","LeftHand","left_hand","right arm","right_arm","aux"};
    resolveAliases(aliases,{"","","","","","RIGHT-FOOT"});
    assert(aliases==std::vector<std::string>({"LeftForeArm","LeftHand","left_hand","right arm","right_arm","RightFoot"}));
    ExternalRig layers;
    layers.bones={"Head","LeftEye","RightEye","helper"};
    auto& layer=layers.parts.emplace_back();
    layer.pmxSurface=Surface::Face;
    layer.vertices={{.02f,1,0}};
    layer.skin.push_back({{.4f,.6f},{1,3}});
    layer.morphs.push_back({channel("瞳小"),{{.01f,0,0}}});
    adapt(layers,{-1,0,0,1});
    assert(layer.pmxSurface==Surface::Iris&&layer.skin[0].weight[0]==1&&layer.skin[0].index[0]==0);
    assert(irisShapes(layers)==1&&layer.morphs.size()==2&&layer.morphs[0].delta[0][0]==.01f);
    ExternalPart material;
    for(auto [name,expected]:{std::pair{"首元",Finish::Neck},{"脖",Finish::Neck},{"肌",Finish::Skin},
        {"手",Finish::Skin},{"颈饰",Finish::Fabric},{"ArmSkin",Finish::Skin},{"metal_trim",Finish::Metal},{"金屬",Finish::Metal},{"羽根",Finish::Feather},
        {"wings",Finish::Feather},{"gloves",Finish::Fabric},{"necklace",Finish::Fabric}}){
        material.authoredName=name;
        assert(finish(material)==expected);
    }
    material.authoredName="A1";material.pmxEnglish="Gold";assert(finish(material)==Finish::Metal);
    material.pmxSurface=Surface::Face;assert(finish(material)==Finish::Face);
    ExternalPart atlas;
    atlas.authoredName="M_actor_body_01";
    atlas.texture="T_actor_body_01_D.png";
    assert(numberedBody(atlas)&&finish(atlas)==Finish::Fabric);
    atlas.texture="T_actor_cloth_01_D.png";assert(!numberedBody(atlas));
    atlas.pmxSurface=Surface::Skin;
    assert(finish(atlas)==Finish::Skin&&std::string(nativeMaterial(atlas.pmxSurface))=="m_bdy");
    std::vector<int> corners{0,1,2,3,5,4,2,6,7};
    auto neck=neckComponents(corners,8,[](int i){return i==0;});
    assert((neck==std::vector<int>{0,1,2,2,6,7})&&(corners==std::vector<int>{3,5,4}));
    assert(definition(Finish::Eye)==Texel({140,180,0,0}));
    assert(definition(Finish::Neck)[0]<definition(Finish::Skin)[0]);
    assert(definition(Finish::Metal)[2]>definition(Finish::Fabric)[2]);
    auto faceShade=shadeTexel({255,243,229,255},Finish::Face);
    assert(faceShade[0]==250&&faceShade[1]==204&&faceShade[2]==190&&faceShade[3]==255);
    Texel dark{25,30,42,255},light{235,220,248,255};
    assert(shadeTexel(light,Finish::Hair)[3]==0&&shadeTexel(light,Finish::Hair)[1]<light[1]);
    assert(hairHighlight(dark)!=dark&&hairHighlight(dark)!=hairHighlight(light));
    auto def=hairDefinition(light,128,48);
    assert(def[0]==188&&def[1]==99&&def[3]>hairDefinition(dark,128,48)[3]);
    assert(shadeTexel(dark,Finish::Detail)==dark);
    ExternalRig speechRig;speechRig.profile="PMX";
    auto& lips=speechRig.parts.emplace_back();
    lips.pmxSurface=Surface::Face;
    lips.vertices={{0,1,.08f},{0,1,.08f}};
    lips.morphs.push_back({"mouth_024",{{0,-.02f,0},{0,0,0}}});
    PmxSpeech speech;
    speech.bind(speechRig,{{"mouth_024",24},{"mouth_032",32},{"mouth_001",1},{"mouth_028",28}});
    std::map<std::string,float> pose;
    speech.update(pose,[](int i){return i==32?100.f:0.f;});
    assert(std::abs(pose.at("mouth_024")-57)<.01f);
    speech.update(pose,[](int i){return i==24||i==32?50.f:0.f;});
    assert(std::abs(pose.at("mouth_024")-71)<.01f);
    speech.update(pose,[](int i){return i==28?100.f:0.f;});
    assert(pose.at("mouth_024")==0);
    lips.morphs.push_back({"mouth_027",{{0,-.005f,0},{0,0,0}}});
    PmxSpeech narrow;narrow.bind(speechRig,{{"mouth_024",24},{"mouth_027",27}});
    narrow.update(pose,[](int i){return i==27?100.f:0.f;});
    assert(std::abs(.2f*pose.at("mouth_024")+.05f*pose.at("mouth_027")-11.3f)<.01f);
    assert(std::abs(pose.at("mouth_024")+pose.at("mouth_027")-100)<.01f);
    narrow.update(pose,[](int){return 0.f;});
    assert(pose.at("mouth_024")==0&&pose.at("mouth_027")==0);
    lips.pmxSurface=Surface::Detail;lips.meshName="唇";
    PmxSpeech separated;separated.bind(speechRig,{{"mouth_024",24}});
    assert(std::abs(separated.measured[24]-20)<.01f);
    lips.meshName="口内";
    PmxSpeech cavity;cavity.bind(speechRig,{{"mouth_024",24}});
    assert(cavity.measured[24]==0);
    ExternalRig arms;arms.profile="PMX";arms.bones={"LeftHand","LeftForeArm_Roll_H","LeftHandIndex1"};
    PmxArmFit::Joints a,b;
    for(std::string side:{"Left","Right"}){
        float sign=side=="Left"?-1.f:1.f;
        int j=0;
        for(auto key:{"Arm","ForeArm","Hand","HandIndex1","HandIndex2"}){
            a[side+key]={0,-.1f*j,0};
            b[side+key]={sign*.1f*j,0,0};++j;
        }
    }
    for(auto* source:{&a,&b}){
        PmxArmFit fit(arms,*source,b);
        ExternalPart p;p.normals={{0,0,1}};p.skin.resize(1);
        auto& w=p.skin[0];w.weight[0]=w.weight[1]=.5f;w.index[1]=1;
        RigPoint result{};
        auto identity=[](RigPoint v){return v;};
        assert(fit.apply(p,0,source->at("LeftHand"),result,identity));
        assert(std::abs(result[0]+.2f)<1.e-6f&&std::abs(result[1])<1.e-6f);
        w.index[0]=w.index[1]=2;
        assert(fit.apply(p,0,source->at("LeftHandIndex2"),result,identity));
        assert(std::abs(result[0]+.4f)<1.e-6f&&std::abs(result[1])<1.e-6f);
    }
    // An angled digit must invert its own fitted rest frame. The palm is
    // straight, so applying its inverse alone cannot recover this fingertip.
    a["LeftHandIndex2"]={.06f,-.38f,0};
    PmxSourcePose sourcePose(arms,a,b);
    auto finger=sourcePose.initial("LeftHandIndex1");
    assert(finger!=sourcePose.initial("LeftHand"));
    auto tip=ExternalCloth::point(finger,b.at("LeftHandIndex2"));
    for(int j=0;j<3;++j)assert(std::abs(tip[j]-a.at("LeftHandIndex2")[j])<1.e-6f);
    arms.profile="FBX";assert(PmxArmFit(arms,a,b).frames.empty());
    ExternalPart lock;lock.vertices={{0,0,0},{1,0,0},{0,1,0}};lock.normals={{0,0,1},{0,.6f,.8f},{0,0,-1}};lock.triangles={0,1,2};
    auto smoothed=strandNormals(lock,.5f);
    assert(smoothed[0][1]>0&&smoothed[2]==lock.normals[2]);
    for(auto text:{"颜","顔","Face","M_FACE","脸部"})assert(classify(text)==Surface::Face);
    for(auto text:{"髪","Hair","頭髮","发","发+"})assert(classify(text)==Surface::Hair);
    for(auto text:{"目光","アイハイライト","eye_highlight","目HL"})assert(classify(text)==Surface::Glint);
    for(auto text:{"瞳","m_eye","iris","目"})assert(classify(text)==Surface::Iris);
    for(auto text:{"Eye Whites","eye-white","Eye_White"})assert(classify(text)==Surface::White);
    assert(eyeBone("eye_L_ctrl")&&eyeBone("eye_R_ctrl")&&!eyeBone("eye_L_ctrl_helper"));
    for(auto text:{"hairpin","发带","洋服","靴","HairAccessory","面饰"})assert(classify(text)==Surface::Body);
    for(auto text:{"睫","眉","口线","teeth","eyelashes","口・鼻線","唇"})assert(classify(text)==Surface::Detail);
    assert(materialSurface("M_eyewhiteshadow_01",.3f)==Surface::Shadow);
    assert(materialSurface("M_hairshadow_01",.3f)==Surface::Shadow);
    assert(materialSurface("M_hairshadow_01",1.f)==Surface::Hair);
    ExternalPart oral;oral.pmxSurface=Surface::Detail;
    for(auto n:{"口腔","舌","歯","唇","teeth","MouthInner","tongue"}){
        oral.authoredName=n;assert(oralDetail(oral));
    }
    for(auto n:{"口・鼻線","口线","眉","MouthLine","MouthShadow","teeth_mask"}){
        oral.authoredName=n;assert(!oralDetail(oral));
    }
    oral.authoredName="唇";oral.diffuse[3]=.5f;assert(!oralDetail(oral));
    assert(classify("白目")==Surface::White&&classify("眼影")==Surface::Shadow);
    assert(channel("ウィンク")=="eye_005"&&channel("blink")=="eye_001"&&channel("未知").empty());
    assert(role("右手捩２",0)=="RightForeArm_Roll_H"&&role("左腕捩1",0)=="LeftArm_Roll_H");
    lock.vertices.insert(lock.vertices.end(),{{0,0,0},{0,-1,0},{-1,0,0}});
    lock.triangles.insert(lock.triangles.end(),{3,4,5});
    lock.normals.insert(lock.normals.end(),{{0,0,1},{0,-.6f,.8f},{0,0,1}});
    smoothed=strandNormals(lock,.65f);
    assert(smoothed[0]==smoothed[3]&&smoothed[2]==lock.normals[2]);
    ExternalRig rig;
    rig.bones={"Spine1","吊饰","joint","joint","Head","feather","左目","髪先","hair7"};
    std::vector<int> parents={-1,0,1,4,0,3,4,4,4};
    auto& p=rig.parts.emplace_back();
    for(int i:{2,5,6,8}){
        RigWeight w{};w.weight[0]=1;w.index[0]=i;p.skin.push_back(w);
    }
    adapt(rig,parents);
    assert(p.skin[0].index[0]==0&&p.skin[1].index[0]==4&&p.skin[2].index[0]==4&&p.skin[3].index[0]==8);
    assert(p.pmxEyes==std::vector<float>({0,0,1,0}));
    parents[0]=1;
    bool rejected=false;
    try{adapt(rig,parents);}catch(const std::runtime_error&){rejected=true;}
    assert(rejected);
    ExternalRig wings;
    wings.bones={"Spine1","groove","L_wingArm_jnt","tip","Head","wingB","swing"};
    auto& fx=wings.parts.emplace_back();
    for(int id:{3,5,6}){
        RigWeight weight{};weight.weight[0]=1;weight.index[0]=id;fx.skin.push_back(weight);
    }
    adapt(wings,{-1,-1,1,2,0,4,1});
    assert(fx.skin[0].index[0]==0&&fx.skin[1].index[0]==4&&fx.skin[2].index[0]==6);
    ExternalRig twist;
    twist.bones={"LeftForeArm","LeftForeArm_Roll_H"};
    RigWeight w{};w.weight[0]=1;w.index[0]=1;
    twist.parts.emplace_back().skin.push_back(w);
    blendTwists(twist,{"左ひじ","左手捩２"});
    auto result=twist.parts[0].skin[0];
    assert(result.index[0]!=result.index[1]&&result.weight[0]==.5f&&result.weight[1]==.5f);
    ExternalCloth c;c.cloth.resize(1);
    assert(c.limitCorrection(.3f,0)==.26f);
    c.pmxHipWidth=.14f;
    assert(c.limitCorrection(.005f,0)==.005f);
    assert(c.limitCorrection(.3f,0)<.05f);
    ExternalRig overlay;
    ExternalPart shadow;shadow.pmxSurface=Surface::Shadow;shadow.diffuse[3]=.4f;
    assert(!translucentOverlay(shadow,overlay));
    overlay.parts.emplace_back().pmxSurface=Surface::Face;
    assert(translucentOverlay(shadow,overlay));
    shadow.diffuse[3]=1;
    assert(!translucentOverlay(shadow,overlay));
}
static void checkSoles(ExternalRig rig,const TargetRig& target){
    rig.parts.clear();
    for(auto side:{"LeftFoot","RightFoot"}){
        auto it=std::find(rig.bones.begin(),rig.bones.end(),side);
        assert(it!=rig.bones.end());
        int id=int(it-rig.bones.begin());
        auto& p=rig.parts.emplace_back();
        p.meshName="shoe";
        RigWeight w{};w.index[0]=id;w.weight[0]=1;
        for(int i=0;i<12;++i){
            auto v=rig.origins[id];
            v[0]+=(i%3==1)?.025f:0;v[2]+=(i%3==2)?.1f:0;
            v[1]-=.135f;
            p.vertices.push_back(v);p.normals.push_back({0,-1,0});
            p.skin.push_back(w);p.triangles.push_back(i);
        }
    }
    auto asymmetric=rig;
    for(auto& v:asymmetric.parts.back().vertices)v[1]+=.02f;
    pmx_model::fit(rig,target);
    for(auto& p:rig.parts)for(auto v:p.vertices)assert(std::abs(v[1])<.002f);
    pmx_model::fit(asymmetric,target);
    assert(std::abs(asymmetric.parts[1].vertices[0][1]-asymmetric.parts[0].vertices[0][1]-.02f)<.0001f);
}
int wmain(int argc,wchar_t** argv){
    ExternalRig metric;
    metric.bones={"Head","LeftFoot","LeftHand","RightHand"};
    metric.origins={{0,.14f,0},{0,.01f,0},{.05f,0,0},{-.05f,0,0}};
    auto& part=metric.parts.emplace_back();
    part.vertices={{0,.12f,0}};
    part.morphs.push_back({"test",{{.001f,0,0}}});
    pmx_model::normalizeUnits(metric);
    pmx_model::normalizeUnits(metric);
    assert(std::abs(metric.origins[0][1]-1.4f)<1e-5f);
    assert(std::abs(part.vertices[0][1]-1.2f)<1e-5f);
    assert(std::abs(part.morphs[0].delta[0][0]-.01f)<1e-5f);
    controls();
    if(argc==1)return 0;
    auto data=Json::parse(std::ifstream(std::filesystem::path(argv[1])));TargetRig target;
    for(auto& [k,v]:data.items())target[k].bind=v.get<RigMatrix>();
    const bool audit=argc>2&&std::wstring_view(argv[2])==L"--source-tables";
    for(int file=audit?3:2;file<argc;++file){
        SourceTables source;
        auto rig=pmx_model::read(argv[file],nullptr,&source);
        auto translated=rig.bones;
        checkSoles(rig,target);
        auto plan=pmx_model::fit(rig,target);
        // Measure the rotation radius of each vertex around its driving digit.
        float worst=0;size_t samples=0;
        for(auto& part:rig.parts)for(size_t i=0;i<part.skin.size();++i){
            auto& w=part.skin[i];
            for(int j=0;j<4;++j)if(w.weight[j]>.5f){
                auto id=w.index[j];auto key=plan.targets.at(id);
                if(key.find("Hand")==key.npos||key.ends_with("Hand"))continue;
                auto& m=plan.bones.at(id).bind;
                using C=ExternalCloth;
                auto center=C::inverseVector(m,C::mul(C::col(m,12),-1));
                auto d=C::sub(part.vertices[i],center);
                worst=std::max(worst,std::sqrt(C::dot(d,d)));++samples;
            }
        }
        std::cerr<<"digit corners "<<samples<<" max radius mm "<<worst*1000<<"\n";
        if(samples)assert(worst<.1f);
        std::map<std::string,int> native;
        for(int n=1;n<=33;n++)native[NumberedRole("mouth",n)]=n;
        PmxSpeech speech;speech.bind(rig,native);
        std::cerr<<"native opening tracks "<<speech.tracks.size()<<" gaps";
        for(int n:{24,25,21,27,23})std::cerr<<" "<<speech.measured[n];
        std::cerr<<"\n";
        for(auto& p:rig.parts)if(p.pmxSurface==Surface::Hair){
            auto normals=strandNormals(p,.65f);
            assert(normals.size()==p.vertices.size());
            for(auto& n:normals)for(float c:n)assert(std::isfinite(c));
        }
        int irises=irisShapes(rig);
        ExternalCloth cloth;cloth.prepare(rig,plan);
        if(!cloth.used.empty()){
            RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            for(float step:{0.f,.04f,.08f,.12f,0.f}){
                for(auto& m:cloth.skin)m=identity;
                cloth.skin[cloth.left][14]=step;cloth.skin[cloth.right][14]=-step;
                cloth.solve();
                for(auto& v:cloth.offset)for(auto x:v)assert(std::isfinite(x));
                assert(cloth.peak<=cloth.pmxHipWidth*.781f);
            }
        }
        Json info={{"clothSteps",cloth.ticks},{"peakMm",cloth.peak*1000},{"parents",rig.parentInfluences},{"irisShapes",irises},{"panelVertices",cloth.cloth.size()},
            {"legSamples",cloth.legs.size()},{"linkedMorphs",plan.morphs},{"meshCount",rig.parts.size()}};
        if(audit){
            info["bones"]=source.bones;
            info["roles"]=translated;
            info["parentsByIndex"]=source.parents;
            info["morphs"]=source.morphs;
            info["morphKinds"]=source.morphKinds;
            info["materials"]=source.materials;
            info["skinTypes"]=source.skinTypes;
        }
        for(const auto& p:rig.parts){
            std::set<std::string> targets,channels;
            assert(p.vertices.size()==p.skin.size());
            assert(p.pmxEyes.empty()||p.pmxEyes.size()==p.skin.size());
            for(const auto& w:p.skin){
                float total=0;
                for(int i=0;i<4;i++){
                    assert(std::isfinite(w.weight[i])&&w.weight[i]>=0);
                    if(w.weight[i])targets.insert(plan.targets.at(w.index[i]));
                    total+=w.weight[i];
                }
                assert(std::abs(total-1)<.001f);
            }
            for(const auto& m:p.morphs){
                assert(m.delta.size()==p.vertices.size());
                channels.insert(m.name);
            }
            info["parts"].push_back({{"finish",int(finish(p))},{"name",p.authoredName},{"material",nativeMaterial(p.pmxSurface)},
                {"overlay",translucentOverlay(p,rig)},{"targets",targets},{"channels",channels},
                {"eyeCorners",std::count_if(p.pmxEyes.begin(),p.pmxEyes.end(),[](float f){return f>0;})}});
        }
        std::cout<<info.dump()<<"\n";
    }
}
