#include "ExternalLiveSurface.hpp"
#include "ExternalFrame.hpp"
#include "ExternalStrands.hpp"
#include "ExternalPanelFit.hpp"
#include "ExternalThumbFit.hpp"
#include "ExternalFingerFit.hpp"
#include "ExternalShoulderFit.hpp"
#include "ExternalCollar.hpp"
#include "ExternalStreamer.hpp"
#include "ExternalSole.hpp"
#include <cassert>
using namespace GakuActors;

static void testRearCollar(){
    ExternalRig rig;
    rig.bones={"Spine2","Collar_L_A0","Collar_L_A1","Collar_L_A0","Collar_R_A0",
               "Sleeve_L","BackCollar_tip","Collar_link","Collar_loop"};
    rig.parents={"","Spine2","Collar_L_A0","Spine2","Spine2","Spine2","LeftArm",
                 "Collar_loop","Collar_link"};
    std::map<std::string,size_t> index;
    std::vector<size_t> usage(rig.bones.size(),1);
    ExternalPart p;
    for(int i=0;i<int(rig.bones.size());++i){
        index.try_emplace(rig.bones[i],i);
        p.vertices.push_back({-.075f,1.17f,-.08f});p.skin.push_back({{1},{i}});
    }
    rig.parts.push_back(p);
    std::map<std::string,RigPoint> target{{"LeftArm",{-.10f,1.2f,0}},{"RightArm",{.10f,1.2f,0}},
        {"Spine2",{0,1.15f,0}},{"Hips",{0,.9f,0}},{"Neck",{0,1.28f,0}}};
    auto identity=[](auto v){return v;};
    auto resolve=[&]{return RearCollarBindings(rig,usage,index,target,identity,identity);};
    assert(resolve()==std::vector<unsigned char>({0,1,1,1,1,0,0,0,0}));
    // A front panel on a duplicated cluster rejects the entire left chain.
    rig.parts[0].vertices[3][2]=.08f;
    assert(resolve()==std::vector<unsigned char>({0,0,0,0,1,0,0,0,0}));
    target["Collar_R_A0"]={};
    assert(resolve()==std::vector<unsigned char>(9,0));
}

static void testJawContour(){
    using namespace SkinLight;
    std::vector<RigPoint> chin{{0,1.35f,.056f},{-.03f,1.364f,.04f},{.03f,1.364f,.04f}};
    auto c=JawContour::measure(chin,1.38f);
    assert(c.span>.029f&&c.tip==chin.front()[2]);
    assert(!JawContour::measure({chin[0],chin[1]},1.38f).span);
    assert(!JawContour::measure(chin,1.352f).span);
    for(float x:{0.f,.01f,.02f}){
        auto [z,width]=c.boundary(x);
        assert(std::abs(c.boundary(-x)[0]-z)<1e-6f&&width>.0008f&&width<.0017f);
        float y=c.bottom+.36f*x;
        assert(c.sample({x,y,z-width},0)>.99f&&c.sample({x,y,z+width},1)<.01f);
    }
    assert(c.sample({0,1.378f,.042f},.1f)==.1f);
    // One coarse triangle crosses the full transition. Interpolating only
    // the corner weights used to smear this boundary over the whole face.
    ExternalPart p;
    p.vertices={{-.001f,1.35f,.034f},{-.001f,1.35f,.064f},{.001f,1.35f,.034f}};
    p.triangles={0,1,2};p.uv={{0,0},{1,0},{0,1}};
    std::vector<float> w{1,0,1};
    auto raster=field(p,w,64,nullptr,&c);
    assert(raster[64+10]>.95f&&raster[64+40]<.05f);
    // A hard donor transition through the exposed chin used to leave a
    // second, uneven shadow boundary. Keep shade further underneath it.
    assert(raster[64+39]<.01f);
    for(int i=1;i<55;++i)assert(raster[64+i]<=raster[64+i-1]+1e-5f);
    for(float size:{.027f,.030f,.037f}){
        auto shape=c;shape.span=size;
        assert(shape.frontShade({0,c.bottom,c.tip},1)==0);
        assert(shape.frontShade({0,c.bottom,c.tip-size*.6f},0)==1);
        assert(shape.frontShade({-size,c.bottom,.04f},0)==shape.frontShade({size,c.bottom,.04f},0));
        assert(shape.frontShade({0,c.lip,.046f},.37f)==.37f);
        assert(shape.frontShade({0,c.bottom,-.02f},.5f)==.5f);
        // Even an opposing donor gradient must not pull the outer jaw
        // forward when the lateral and depth transitions meet.
        for(float level:{.25f,.5f,.75f}){
            float previous=1;
            for(int i=0;i<=135;++i){
                float x=i*.01f*size,lo=.006f,hi=.08f;
                auto v=RigPoint{x,c.bottom+.5f*x,0};
                for(int j=0;j<20;++j){
                    v[2]=(lo+hi)/2;
                    if(shape.frontShade(v,float(i%2))>level)lo=v[2];else hi=v[2];
                }
                if(lo>.016f&&previous>.016f)assert(lo<=previous+.000001f);
                previous=lo;
            }
        }
    }
    p.morphs.push_back({"mouth_024",std::vector<RigPoint>(3,{0,-.004f,0})});
    assert(field(p,w,64,nullptr,&c)==field(p,w,64));
}

static void testJawSideFade(){
    using namespace SkinLight;
    JawContour c;
    c.bottom=1.35f;c.tip=.056f;c.span=.0345f;c.lip=1.39f;c.reference=1;
    ExternalPart p;
    // Both halves cross the old mask at 27 mm. The measured contour
    // reaches 22 mm, so a direct opacity fade doubles back.
    p.vertices={{.03f,1.367f,.017f},{.06f,1.367f,.017f},{.03f,1.367f,.037f},
                {-.03f,1.367f,.017f},{-.06f,1.367f,.017f},{-.03f,1.367f,.037f}};
    p.triangles={0,1,2,3,4,5};
    auto depths=c.sideDepths(p,{1,1,0,1,1,0});
    for(float d:depths)assert(std::abs(d-.027f)<1e-6f);
    for(float sign:{-1.f,1.f}){
        for(float x:{0.f,.025f,.033f,.042f,.05f}){
            RigPoint v{sign*x,1.35f+x*.48f,c.boundary(x)[0]};
            assert(c.sample(v,.31f,depths)==c.sample(v,.31f));
        }
        float previous=1;
        for(int i=0;i<=36;++i){
            float x=.033f+i*.00025f,lo=.016f,hi=.04f;
            for(int j=0;j<18;++j){
                float z=(lo+hi)*.5f;
                if(c.sample({sign*x,1.367f,z},(.037f-z)/.02f,depths)>.5f)lo=z;
                else hi=z;
            }
            assert(lo<=previous+.00001f);
            previous=lo;
        }
    }
    // No crossing or a deeper continuation must retain the original field.
    assert((c.sideDepths(p,{1,1,1,1,1,1})==std::array<float,2>{}));
    for(auto& v:p.vertices)v[2]-=.006f;
    assert((c.sideDepths(p,{1,1,0,1,1,0})==std::array<float,2>{}));
}

static void testPosteriorJaw(){
    using namespace SkinLight;
    RigPlan plan;plan.targets={"Head","Neck"};
    ExternalPart face;
    face.vertices={{0,1.36f,.016f},{.018f,1.37f,.008f},{.028f,1.38f,-.005f},
                   {.028f,1.381f,-.017f},{.022f,1.386f,-.031f},{.04f,1.4f,-.02f},
                   {-.03f,1.38f,-.01f},{-.03f,1.38f,-.02f},{-.04f,1.39f,-.02f}};
    face.triangles={0,1,5,1,2,5,2,3,5,3,4,5,6,7,8};
    face.normals.assign(9,{0,-.8f,-.6f});
    face.skin.assign(9,RigWeight{{1},{0}});
    ExternalPart neck=face;
    neck.neckSurface=true;
    neck.vertices[5][1]-=.05f;
    neck.normals.assign(9,{1,0,0});
    JawSeam seam;
    seam.match(face,neck,plan,face.normals,1.39f);
    auto rim=seam.find(face);
    assert(rim&&rim->size()==5&&rim->contains(4)&&!rim->contains(6));
    std::vector<float> weights(9);
    seam.feather(face,1.39f,weights,face.normals);
    assert(weights[3]==1&&weights[4]==1&&weights[6]==0);
    std::vector<RigPoint> joined;
    assert(seam.join(neck,joined)==5&&joined[4]==face.normals[4]&&joined[6]==neck.normals[6]);
    neck.skin[2].index[0]=1;
    JawSeam broken;
    broken.match(face,neck,plan,face.normals,1.39f);
    assert(broken.find(face)->size()==2);
    neck.skin[2].index[0]=0;neck.neckSurface=false;
    JawSeam mixed;
    mixed.match(face,neck,plan,face.normals,1.39f);
    assert(mixed.find(face)->size()==2);

    // A strip narrower than a pixel must not cast the extra shade
    // into the empty column beside it. A conflicting island still wins.
    face.triangles={2,3,4};face.uv.resize(9);
    face.uv[2]={.50f,.25f};face.uv[3]={.52f,.25f};face.uv[4]={.52f,.75f};
    JawContour c;c.bottom=1.35f;c.tip=.056f;c.span=.034f;c.lip=1.39f;
    weights[2]=weights[3]=weights[4]=.3f;
    auto map=field(face,weights,32,rim,&c);
    assert(map[12*32+16]>.9f&&map[12*32+15]==0);
    for(int i=0;i<3;++i)face.uv[6+i]=face.uv[2+i];
    face.triangles.insert(face.triangles.end(),{6,7,8});
    assert(field(face,weights,32,rim,&c).empty());
}

static void testHandLight(){
    RigPlan plan;
    plan.targets={"LeftHand","LeftHandIndex1","LeftHandIndex2","LeftHandIndex3",
                  "RightHand","RightHandThumb1","RightHandThumb2","RightHandThumb3","LeftHand_H"};
    ExternalPart part;
    for(int j=0;j<9;++j)for(int i=0;i<3;++i){
        part.triangles.push_back(int(part.vertices.size()));
        part.vertices.push_back({float(j*2+(i==1)),float(i==2),0});
        part.normals.push_back({.6f,0,.8f});
        part.skin.push_back({{1},{j}});
    }
    using Color=std::array<unsigned char,4>;
    std::vector<Color> colors(27,{81,0,0x83,144});
    colors[1][2]=0x80;
    auto hull=BuildOutline(part,colors,1,true);
    std::vector<unsigned char> bare(27,1);
    std::fill(bare.begin()+16,bare.begin()+24,0);
    std::vector<float> coverage;
    std::vector<RigPoint> normals;
    assert(FitHandLight(part,plan,&bare,hull,12,colors,normals,coverage)==12);
    assert(colors[0][2]==0x8c&&colors[1][2]==0x80&&colors[3][2]==0x8a);
    assert(colors[6][2]==0x85&&colors[9][2]==0x83);
    for(int i=0;i<27;++i){
        assert(coverage[i]==(i<12?1.f:0.f));
        if(i<12)assert(normals[i][2]>.9f&&std::abs(SkinLight::dot(normals[i],normals[i])-1)<1e-5f);
        else assert(normals[i]==part.normals[i]&&colors[i][2]==0x83);
    }
    auto saved=normals;
    normals.clear();
    colors.assign(27,{81,0,0,144});
    assert(FitHandLight(part,plan,nullptr,{},0,colors,normals,coverage)==24);
    for(int i=0;i<24;++i)assert(normals[i]==saved[0]&&colors[i][2]==0);
    bare.clear();
    assert(!FitHandLight(part,plan,&bare,hull,12,colors,normals,coverage));
    part.neckSurface=true;
    assert(!FitHandLight(part,plan,nullptr,hull,12,colors,normals,coverage));
    ExternalPart tiles;
    tiles.vertices.resize(6);
    tiles.triangles={0,1,2,3,4,5};
    tiles.uv={{0,0},{.4f,0},{0,.4f},{.6f,1.6f},{1,1.6f},{1,2}};
    auto raster=[&]{return SkinLight::field(tiles,{1,1,1,0,0,0},32,nullptr,nullptr,true);};
    assert(raster().at(33)>.99f);
    tiles.uv[3]={0,1};tiles.uv[4]={.4f,1};tiles.uv[5]={0,1.4f};
    assert(raster().empty());
    tiles.uv[4][1]=.9f;
    assert(raster().empty());
}

static void testImportedFaceLight(){
    ExternalPart p;
    p.meshName="Face";
    p.vertices={{0,1.34f,.07f},{.01f,1.36f,.07f},{.02f,1.33f,.07f}};
    p.normals.assign(3,{0,0,1});
    p.uv={{.1f,.3f},{.2f,.3f},{.1f,.303f}};
    p.triangles={0,1,2};
    assert(!NativeFaceSkin(p,"SEKAI"));
    p.morphs.push_back({"mouth_024",{{0,-.008f,0},{},{}}});
    assert(NativeFaceSkin(p,"SEKAI"));
    for(auto name:{"mtl_chr_eyelash_00","mtl_chr_Eyebrow_00.002","mtl_chr_eye_00","mtl_chr_ehl_00"}){
        p.authoredName=name;
        assert(!NativeFaceSkin(p,"SEKAI"));
    }
    p.meshName="M_Face";
    assert(NativeFaceSkin(p,"UMA")&&!NativeFaceSkin(p,"SCSP"));
    p.meshName="M_Head";
    assert(NativeFaceSkin(p,"CGSS"));
    assert(!NativeFaceSkin(p,"PMX"));
    p.pmxSurface=ExternalPart::PmxSurface::Face;
    assert(NativeFaceSkin(p,"PMX"));
    SkinLight::JawSeam::Corners seam{{0,p.normals[0]},{1,p.normals[1]}};
    auto side=[&](size_t budget){return SkinLight::neckFieldSide(p,&seam,budget);};
    assert(SkinLight::neckFieldSide(p,nullptr,1024*1024)==256);
    assert(side(1024*1024)==1024&&side(512*512)==512&&side(512*512-1)==256);
    p.uv[2][1]=.31f;
    assert(side(1024*1024)==512);
    p.uv[2][1]=.5f;
    assert(side(1024*1024)==256);
    p.uv[2][1]=.3f;
    assert(side(1024*1024)==256);
    p.uv.pop_back();
    assert(side(1024*1024)==256);
}

static void testScspFaceNormals(){
    ExternalPart p;
    p.meshName="face";
    p.vertices={{0,1.33f,.09f},{.027f,1.34f,.08f},{0,1.33f,.09f},{0,1.25f,.09f}};
    p.normals={{.6f,0,.8f},{.6f,0,.8f},{0,0,-1},{0,-1,0}};
    p.morphs.push_back({"mouth_024",{{0,-.004f,0},{},{},{}}});
    const auto original=p.normals;
    FaceLightReference ref;
    SkinLight::Jaw jaw;
    std::vector<RigPoint> out;
    size_t matches=0,jawMatches=0;
    auto fit=[&](float strength,float lower){
        out.clear();
        return FitScspFaceNormals(p,ref,jaw,strength,lower,out,matches,jawMatches);
    };
    assert(!fit(1,.65f)&&out.empty());
    ref.samples.push_back({0,0,{0,-.2f,.98f}});
    assert(!fit(0,0)&&out.empty());
    assert(fit(1,.65f)==1&&matches==1&&!jawMatches);
    assert(out[0][2]>.97f&&out[0][1]<-.19f);
    for(int i=1;i<4;++i)assert(out[i]==original[i]);
    assert(fit(.5f,0)==1&&out[0][0]>0&&out[0][0]<.6f);
    assert(p.normals==original&&p.morphs[0].delta[0][1]==-.004f);
    // Oblique cheek outside the central field, mirrored left/right. The
    // same projected position at the ear or on an inward layer stays raw.
    for(float sign:{-1.f,1.f}){
        p.vertices[1]={sign*.060f,1.35f,.026f};
        p.normals[1]={sign*.96f,0,.28f};
        ref.cheeks={{sign*.060f,.020f,{sign*.6f,0,.8f}}};
        assert(fit(1,0)==1&&std::abs(out[1][2]-.8f)<1e-5f);
        assert(fit(.5f,0)==1&&out[1][2]>.28f&&out[1][2]<.8f);
        assert(fit(0,1)==0&&out[1]==p.normals[1]);
        p.vertices[1][2]=.004f;
        assert(fit(1,0)==1&&out[1]==p.normals[1]);
        p.vertices[1][2]=.026f;
        p.normals[1][0]*=-1;
        assert(fit(1,0)==1&&out[1]==p.normals[1]);
    }
    p.morphs.clear();
    assert(!fit(1,1)&&out.empty()&&!matches);
}

static void testSurfaceShadows(){
    FaceLightReference donor;
    ExternalPart tongue;
    tongue.vertices.resize(3);
    tongue.normals={{0,1,0},{0,-1,0},{1,0,0}};
    std::vector<RigPoint> lit;
    assert(!FitOralLight(tongue,donor,lit)&&lit.empty());
    donor.samples.push_back({0,0,{0,-.223f,.975f}});
    assert(FitOralLight(tongue,donor,lit)&&lit.size()==3);
    assert(lit[0]==lit[1]&&lit[1]==lit[2]&&lit[0][2]>.97f&&lit[0][1]<-.22f);
    assert(tongue.normals[0][1]==1&&tongue.normals[1][1]==-1);
    donor.samples[0].normal={0,0,-1};
    assert(!FitOralLight(tongue,donor,lit));
    for(bool cast:{false,true})for(bool twoSided:{false,true})for(bool receive:{false,true}){
        auto check=[&](ShadowSurface surface,int mode,bool lit){
            auto result=SurfaceShadow(surface,cast,twoSided,receive);
            assert(result.castMode==mode&&result.receive==lit);
        };
        int mode=cast?(twoSided?2:1):0;
        check(ShadowSurface::Solid,mode,true);
        check(ShadowSurface::Face,mode,receive);
        check(ShadowSurface::Mouth,0,receive);
        check(ShadowSurface::Overlay,0,false);
    }
}

static void testNapeWeights(){
    using namespace SkinLight;
    RigPlan plan;plan.targets={"Head","Neck","Spine2"};
    ExternalPart strip;
    strip.neckSurface=true;
    strip.vertices={{0,1.390f,-.040f},{0,1.380f,-.040f},{.006f,1.380f,-.040f},
                    {0,1.380f,-.040f},{.006f,1.380f,-.040f},{0,1.370f,-.040f}};
    strip.triangles={0,1,2,3,4,5};
    strip.skin.assign(6,RigWeight{{.7f,.3f},{1,0}});
    strip.skin[0]={{1},{0}};
    strip.skin[5]={{.8f,.2f},{1,0}};
    JawSeam seam;
    seam.rims[&strip][0]={0,-1,0};
    std::vector<RigWeight> out;
    assert(seam.easeNape(strip,plan,out)==4&&out.size()==6);
    for(int i=1;i<=4;++i){
        assert(out[i].index[0]==1&&out[i].index[1]==0);
        assert(std::abs(out[i].weight[1]-.495f)<.00001f&&out[i].weight[0]+out[i].weight[1]==1.f);
        assert(strip.skin[i].weight[0]==.7f);
    }
    assert(out[0].weight[0]==1&&out[5].weight[0]==.8f);
    // No smoothing across a missing neighbour, alternate binding, front
    // throat, already smooth gradient or a shared garment atlas.
    out.clear();
    strip.skin[5].index[0]=2;
    assert(!seam.easeNape(strip,plan,out)&&out.empty());
    strip.skin[5].index[0]=1;
    strip.neckSurface=false;
    assert(!seam.easeNape(strip,plan,out)&&out.empty());
    strip.neckSurface=true;
    for(auto& v:strip.vertices)v[2]=.012f;
    assert(!seam.easeNape(strip,plan,out)&&out.empty());
    for(auto& v:strip.vertices)v[2]=-.04f;
    for(int i=1;i<=4;++i)strip.skin[i]={{.6f,.4f},{0,1}};
    assert(!seam.easeNape(strip,plan,out)&&out.empty());
    strip.triangles.resize(3);strip.skin[1]={{.7f,.3f},{1,0}};
    assert(!seam.easeNape(strip,plan,out)&&out.empty());
}

static void testCompressedRim(){
    using namespace SkinLight;
    ExternalPart face;
    face.vertices={{.01f,1.37f,-.03f},{.02f,1.37f,-.03f},{.015f,1.384f,-.04f}};
    face.normals.assign(3,{0,-1,0});
    face.uv={{.25f,.25f},{.75f,.25f},{.5f,8.75f/32}};
    face.triangles={0,1,2};
    JawSeam::Corners rim{{0,face.normals[0]},{1,face.normals[1]}};
    JawContour c;c.bottom=1.35f;c.tip=.056f;c.span=.034f;c.lip=1.39f;
    // The same bilinear footprint straddles the rim and the next row.
    auto map=field(face,{1,1,0},32,&rim,&c);
    assert(map[8*32+16]==1&&map[9*32+16]==0);
    auto moving=face;
    moving.morphs.push_back({"mouth_024",std::vector<RigPoint>(3,{0,-.004f,0})});
    assert(field(moving,{1,1,0},32,&rim,&c)[8*32+16]<.5f);
    // A second downward-facing island touching at one corner is not
    // part of the rim patch, even when its UVs coincide exactly.
    face.vertices.push_back({-.02f,1.37f,-.03f});
    face.vertices.push_back({-.015f,1.384f,-.04f});
    face.uv.push_back(face.uv[1]);face.uv.push_back(face.uv[2]);
    face.normals.resize(5,{0,-1,0});
    face.triangles.insert(face.triangles.end(),{0,3,4});
    map=field(face,{1,1,0,1,0},32,&rim,&c);
    assert(map[8*32+16]<.5f);
}

static void testNeckRing(){
    using namespace SkinLight;
    RigPlan plan;plan.targets={"Head","Neck"};
    ExternalPart face;
    face.vertices={{0,1.36f,.016f},{.015f,1.365f,.008f},{.027f,1.37f,-.002f},
                   {.03f,1.375f,-.027f},{.04f,1.4f,-.02f}};
    face.triangles={0,1,4,1,2,4,2,3,4};
    face.normals={{0,-1,0},{0,-1,0},{1,0,0},{1,0,0},{1,0,0}};
    face.skin.assign(5,RigWeight{{.7f,.3f},{0,1}});
    auto neck=face;
    neck.neckSurface=true;
    neck.vertices[4][1]-=.04f;
    auto count=[&](){
        JawSeam seam;
        seam.match(face,neck,plan,face.normals,1.39f);
        return seam.find(face)->size();
    };
    assert(count()==4);
    auto split=face;
    split.vertices.push_back(face.vertices[2]);
    split.skin.push_back(face.skin[2]);
    split.triangles.insert(split.triangles.end(),{5,3,4});
    split.normals.push_back({.98f,-.199f,0});
    auto paired=[&](bool smooth){
        JawSeam seam;
        seam.match(split,neck,plan,split.normals,1.39f);
        auto upper=split.normals,lower=neck.normals;
        seam.join(split,upper);seam.join(neck,lower);
        assert(upper[2]==lower[2]&&upper[0]==split.normals[0]);
        if(smooth){
            assert(upper[2]==upper[5]&&upper[2]!=split.normals[2]);
            assert(std::abs(dot(upper[2],upper[2])-1)<.0001f);
        }else assert(upper==split.normals);
    };
    paired(true);
    split.normals[5]={.6f,-.8f,0};
    paired(false);
    split.vertices[2]=split.vertices[5]=neck.vertices[2]={0,1.37f,-.05f};
    split.normals[2]={.38f,-.2f,-.903f};
    split.normals[5]={-.38f,-.2f,-.903f};
    neck.normals[2]={0,0,-1};
    paired(true);
    neck.vertices[2]=face.vertices[2];neck.normals[2]=face.normals[2];
    neck.skin[2]=RigWeight{{.9f,.1f},{0,1}};
    assert(count()==2);
    neck.skin[2]=face.skin[2];neck.normals[2]={0,0,1};
    assert(count()==2);
    neck.normals[2]=face.normals[2];neck.neckSurface=false;
    assert(count()==2);
    // An integrated upper neck on a mixed atlas must be neck-bound.
    face.skin.assign(5,RigWeight{{1},{1}});neck.skin=face.skin;
    assert(count()==4);
    // Shallow co-skinned side seams can cross the pivot on PMX skin.
    face.skin.assign(5,RigWeight{{1},{0}});neck.skin=face.skin;
    face.vertices[2][2]=neck.vertices[2][2]=.006f;
    neck.pmxSurface=ExternalPart::PmxSurface::Skin;
    face.normals[2]=neck.normals[2]={.866f,-.5f,0};
    face.normals[3]=neck.normals[3]={.7f,-.714f,0};
    assert(count()==4);
    neck.normals[2]={0,-1,0};
    assert(count()==2);
}

static void testJawSeam(){
    using namespace SkinLight;
    RigPlan plan;plan.targets={"Head","Neck","Chest"};
    ExternalPart face;
    face.vertices={{-.01f,1.36f,.008f},{0,1.36f,.014f},{0,1.354f,.018f},
                   {0,1.36f,.014f},{.001f,1.36f,.015f},{0,1.38f,.07f}};
    face.triangles={0,1,2,3,4,5};
    face.uv={{.2f,.001f},{.8f,.001f},{.5f,.6f},{.8f,.001f},{.85f,.3f},{.94f,.8f}};
    face.normals.assign(6,{0,-1,0});face.normals[4]={0,0,1};
    face.skin.assign(6,RigWeight{{1},{0}});
    auto fitted=face.normals;
    fitted[1]=fitted[3]={0,-.8f,.6f};
    ExternalPart body=face;
    body.vertices.resize(3);body.normals.resize(3);body.skin.resize(3);
    body.vertices[1][0]+=.00005f;
    body.vertices[2][1]-=.03f;
    body.triangles={1,0,2};
    JawSeam seam;
    seam.match(face,body,plan,fitted,1.38f);
    assert(seam.find(face)&&seam.find(face)->size()==3&&seam.find(body)->size()==2);
    std::vector<float> w{0,0,0,.2f,0,.4f};
    seam.feather(face,1.38f,w,fitted);
    assert(w[0]==1&&w[1]==1&&w[2]==1&&w[3]==1&&w[4]==0&&w[5]==.4f);
    // A duplicated corner connects a low-Z side patch to the jaw. A
    // nearby but disconnected triangle and frontal skin must stay intact.
    auto side=face;
    side.vertices.insert(side.vertices.end(),{face.vertices[2],{.014f,1.36f,.009f},
        {.018f,1.36f,.01f},{.014f,1.36f,.008f},{.015f,1.36f,.008f},{.014f,1.361f,.008f}});
    side.normals.resize(12,{0,-.86f,-.1f});
    side.normals[8]={0,-.75f,.66f};
    side.triangles.insert(side.triangles.end(),{6,7,8,9,10,11});
    side.skin.resize(12,RigWeight{{1},{0}});
    JawSeam patch;patch.match(side,body,plan,side.normals,1.38f);
    std::vector<float> values(12,0);
    patch.feather(side,1.38f,values,side.normals);
    assert(values[7]==1&&values[8]==0&&values[9]==0&&values[10]==0&&values[11]==0);
    assert(values[2]==values[6]);
    auto map=field(face,w,32,seam.find(face));
    assert(map[16]==1&&map[31*32+16]==1);
    // Diagonal UV islands must stay continuous between corner samples.
    face.uv[0]={.13f,.17f};face.uv[1]={.69f,.46f};
    map=field(face,w,64,seam.find(face));
    for(int i=0;i<=128;i++){
        float t=i/128.f;
        int x=int(std::lerp(.13f,.69f,t)*64-.5f),y=int(std::lerp(.17f,.46f,t)*64-.5f);
        for(int d:{0,1,64,65})assert(map[64*y+x+d]==1);
    }
    // A mirrored non-skin island takes precedence over a rim constraint.
    for(int i=0;i<3;i++)face.uv[i+3]=face.uv[i];
    assert(field(face,{1,1,1,0,0,0},64,seam.find(face)).empty());
    std::vector<RigPoint> out;
    assert(seam.join(body,out)==2&&out[1]==fitted[1]&&out[2]==body.normals[2]);
    std::vector<unsigned char> skin={1,0,1};
    out.clear();
    assert(seam.join(body,out,&skin)==1&&out[1]==body.normals[1]);
    // Isolated contacts, clothing and different bind bones must not join.
    for(int bone:{1,2}){
        body.skin[1].index[0]=bone;
        JawSeam none;none.match(face,body,plan,fitted,1.38f);
        assert(!none.find(face)&&!none.find(body));
    }
    // An integrated upper neck can have forward-facing normals on both sides.
    for(auto* part:{&face,&body})for(auto& s:part->skin)s.index[0]=1;
    face.normals.assign(6,{0,0,1});
    JawSeam integrated;integrated.match(face,body,plan,face.normals,1.38f);
    assert(integrated.find(body)&&integrated.find(body)->size()==2);
    body.vertices[1][0]=.0002f;
    JawSeam apart;apart.match(face,body,plan,face.normals,1.38f);
    assert(!apart.find(face));
}

static void testSkinLight(){
    using namespace SkinLight;
    assert((definition(0,128)==std::array<unsigned char,4>{0,188,0,0}));
    assert((definition(127.5f,0)==std::array<unsigned char,4>{188,0,0,0}));
    ExternalPart p;
    p.vertices.resize(6);
    p.uv={{0,0},{1,0},{0,1},{0,0},{1,0},{0,1}};
    p.triangles={0,1,2};
    auto mask=field(p,{1,1,1,0,0,0},16);
    assert(mask[3*16+3]>.99f&&mask.back()==0);
    p.triangles.insert(p.triangles.end(),{3,4,5});
    assert(field(p,{1,1,1,0,0,0},16).empty());
    p.uv[2][0]=NAN;
    assert(field(p,{1,1,1,0,0,0},16).empty());
    unsigned char pixels[]{255,218,210,255,48,26,80,255,255,214,185,0,255,255,255,255};
    p.uv={{0,0},{1,0},{0,1},{1,1},{0,0},{0,0}};
    auto ok=sample(p,pixels,2,2);
    assert((ok==std::vector<unsigned char>{1,0,0,0,1,1}));
    RigPlan plan;plan.targets={"RightForeArm","RightHand","RightHandIndex1","Neck"};
    TargetRig target;
    for(auto k:{0,1})target[plan.targets[k]].bind={1,0,0,0,0,1,0,0,0,0,1,0,k?-.526f:-.32f,-1.25f,0,1};
    p.vertices={{.32f,1.27f,0},{.32f,1.27f,0},{.32f,1.27f,0},{.32f,1.27f,0},
                {.526f,1.266f,0},{.526f,1.266f,0}};
    p.skin.resize(6,RigWeight{{1},{0}});
    p.skin[4].index[0]=1;p.skin[5].index[0]=2;
    p.normals.resize(6,{0,.8f,.6f});
    std::vector<RigPoint> out;
    Body band;
    band.fit(p,plan,target,&ok,1.34f,out);
    assert(band.elbows==1&&band.wrists==1&&out[0][1]>.8f&&out[4][1]>.8f);
    for(int k:{1,2,3,5})assert(out[k]==p.normals[k]&&band.coverage[k]==0);
    assert(std::abs(dot(out[0],out[0])-1)<1e-5f);
    out.clear();
    Body wristOnly;
    wristOnly.fit(p,plan,target,&ok,1.34f,out,1.f,0.f);
    assert(out[0]==p.normals[0]&&out[4][1]>.99f&&wristOnly.coverage[0]==1);
    p.neckSurface=true;
    p.vertices.assign(6,{0,1.32f,.012f});p.skin.assign(6,RigWeight{{1},{3}});
    Body collar;
    collar.fit(p,plan,target,&ok,1.34f,out);
    assert(collar.throat==3&&collar.neck[0]==0&&collar.coverage[1]==0);
    assert(jawUnderside(1.35f,1.34f,{0,0,1})==0);
    assert(jawUnderside(1.32f,1.34f,{0,-1,0})==0);
    assert(jawUnderside(1.35f,1.34f,{0,-1,0})==1);
    ExternalRig rig;
    ExternalPart pmxFace;
    pmxFace.pmxSurface=ExternalPart::PmxSurface::Face;
    pmxFace.vertices={{0,1.34f,.07f}};
    pmxFace.morphs.push_back({"mouth_024",{{0,-.005f,0}}});
    rig.parts.push_back(pmxFace);
    assert(ChinLevel(rig)==1.34f);
    p.neckSurface=false;
    Body integrated;
    integrated.fit(p,plan,target,nullptr,ChinLevel(rig),out);
    assert(integrated.throat==6&&integrated.neck[0]==0&&integrated.wrists==0);

    Jaw raw;
    std::set<int> skin;
    std::vector<RigPoint> verts,dirs;
    for(int i=0;i<160;i++){
        skin.insert(i);
        verts.push_back({.001f,1.35f,i<80?.081f:.058f});
        dirs.push_back(i<80?RigPoint{0,-.28f,.96f}:RigPoint{0,-1,0});
    }
    raw.prepare(verts,dirs,skin);
    p.vertices={verts.front(),verts.back(),{0,1.4f,.08f}};
    out={{0,-.6f,.8f},{0,-.8f,.6f},{0,-.6f,.8f}};
    auto original=out;
    std::vector<float> floor;
    assert(raw.fit(p,out,floor,1.38f)==2&&out[0][1]>original[0][1]&&out[1][1]<original[1][1]);
    assert(floor[0]==0&&floor[1]>.94f&&out[2]==original[2]);
    out=original;
    assert(raw.fit(p,out,floor,1.38f,0.f)==2&&out==original&&floor[1]>0);
    out=original;
    assert(raw.fit(p,out,floor,1.352f)==0&&out==original);
    raw.prepare(verts,dirs,{});
    assert(raw.fit(p,out,floor,1.38f)==0);
}

static void testSkirtContacts(){
    {
        // A narrow fold can start inside the animated leg while no edge
        // needs stretching. Protect the bind-pose seams and immobile corners.
        auto setup=[](bool seam,bool sewn=false){
            ExternalRig rig;
            RigPlan plan;
            plan.targets={"LeftUpLeg","LeftLeg","LeftFrontSkirt1_S","Hips"};
            RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            plan.bones.assign(4,{identity,nullptr});
            plan.bones[0].bind[12]=plan.bones[1].bind[12]=.075f;
            plan.bones[0].bind[13]=-.88f;plan.bones[1].bind[13]=-.5f;
            auto& body=rig.parts.emplace_back();
            body.vertices={{-.14f,.73f,.08f},{-.01f,.73f,.08f},{-.01f,.85f,.08f},{-.14f,.85f,.08f}};
            body.triangles={0,1,2,2,3,0};
            for(int k=0;k<8;++k)body.vertices.push_back({-.14f+.018f*k,.75f,.08f});
            body.skin.assign(body.vertices.size(),RigWeight{{1},{0}});
            auto& panel=rig.parts.emplace_back();
            panel.vertices={{-.11f,.78f,.10f},{-.072f,.78f,seam?.078f:.112f},{-.08f,.816f,.12f}};
            if(sewn)panel.vertices[0]=rig.parts.front().vertices[0];
            panel.skin.assign(3,RigWeight{{1},{2}});
            panel.skin[0]=RigWeight{{1},{0}};
            panel.triangles={0,1,2};
            ExternalPanelFit fit;fit.prepare(rig,plan);
            fit.skin.assign(plan.bones.size(),identity);
            return fit;
        };
        // Native thigh advance and lateral travel stretch the diagonal
        // below a pinned hip. A normal-only projection leaves it exposed.
        auto lifted=setup(false);
        lifted.skin[0][12]=-.010f;
        lifted.skin[0][13]=-.012f;
        lifted.skin[0][14]=.035f;
        lifted.solve();
        assert(!lifted.exposedCount(lifted.posed));
        assert(lifted.contacts&&!lifted.flipped&&!lifted.splitAfter);
        assert(lifted.posed[1][2]>.115f);
        assert(lifted.dot(lifted.offset[0],lifted.offset[0])==0);
        auto raised=lifted.offset;
        lifted.solve();assert(lifted.offset==raised);
        lifted.skin[0][12]=lifted.skin[0][13]=lifted.skin[0][14]=0;
        lifted.solve();assert(!lifted.contacts);
        auto fit=setup(false);
        fit.solve();assert(!fit.contacts);
        fit.skin[2][14]=-.034f;fit.solve();
        assert(fit.contacts&&fit.posed[1][2]>.08f&&!fit.remaining&&!fit.flipped);
        assert(fit.posed[0]==fit.cloth[0].rest);
        // Opening a previously hidden crossing is worse even if fewer
        // triangles are hit. A closed curtain hides all horizontal rays.
        auto cover=fit;
        std::vector<RigPoint> pierced{{-.11f,.78f,.10f},{-.072f,.78f,.078f},{-.08f,.816f,.086f}};
        assert(cover.exposedCount(pierced)==1);
        // A moving fold outside this triangle can reveal it. The guard
        // must still count the stationary seam within the swept heights.
        cover.check.clear();
        assert(cover.exposedCount(pierced,.76f,.82f)==1);
        assert(cover.exposedCount(pierced,.9f,1.1f)==0);
        assert(cover.exposedCount(fit.posed)==0);
        auto& shell=cover.skirtShell;
        for(float y:{.65f,.92f})for(auto p:std::array<RigPoint,4>{{
            {-.18f,y,.04f},{.01f,y,.04f},{.01f,y,.18f},{-.18f,y,.18f}
        }})pierced.push_back(p);
        for(size_t j=0;j<4;++j){
            auto a=j+3,b=(j+1)%4+3;
            shell.shell.push_back({a,b,b+4});shell.shell.push_back({b+4,a+4,a});
        }
        shell.points=pierced;shell.tree.clear();shell.build(0,shell.shell.size());
        assert(cover.exposedCount(pierced)==0);
        auto first=fit.offset;fit.solve();assert(fit.offset==first);
        fit.skin[2][14]=0;fit.solve();assert(!fit.contacts);
        auto sewn=setup(false,true);
        sewn.skin[2][14]=-.034f;sewn.solve();assert(!sewn.contacts);
        auto seam=setup(true);
        seam.solve();assert(!seam.contacts);
    }
}

static void testExternalFrame(){
    ExternalFrame a,b;
    ExternalFrame::Matrix p{},q{},r{};
    p[12]=.102f;q[12]=.113f;r[12]=.126f;
    // Early observation can land on either side of the animation job.
    a.observe(40,p);assert(a.begin(40,true));a.commit(40,p);
    a.observe(41,p);assert(a.begin(41,true));assert(!a.rendered(41));a.commit(41,q);
    assert(a.rendered(41)&&!a.rendered(40));
    assert(a.shown==q&&a.earlyRepeats==1&&a.advancedLate==1&&a.renderRepeats==0);
    assert(!a.begin(41,true)&&!a.begin(41,false));
    assert(b.begin(41,true));b.commit(41,r);
    a.observe(42,r);assert(a.begin(42,true));a.commit(42,r);
    assert(a.renders==3&&a.renderPairs==2&&a.changedAfterTick==1);
    // Holds and seeks are legitimate. Never extrapolate or fill missing frames.
    assert(a.begin(43,true));a.commit(43,r);
    assert(a.renderRepeats==1&&a.shown==r);
    assert(a.begin(55,false));a.commit(55,p);
    assert(!a.rendered(55)&&!a.begin(55,true)&&!a.rendered(55));
    assert(a.fallbacks==1&&a.renderPairs==3&&a.shown==p);
    assert(a.begin(-1,false));a.commit(-1,p);assert(a.begin(-1,false));
    assert(!a.rendered(-1));
}
int main(){
    for(auto role:{"m_bdy","m_bdyco"}){
        assert(GakuActors::SurfaceFit::isolateCostumeRamp(role,false));
        assert(!GakuActors::SurfaceFit::isolateCostumeRamp(role,true));
    }
    for(auto role:{"m_hir","m_hirco","m_eye","m_ebs","m_fce","m_fcp","m_ehl"})
        assert(!GakuActors::SurfaceFit::isolateCostumeRamp(role,false));
    testImportedFaceLight();
    testScspFaceNormals();
    testExternalFrame();
    testSkirtContacts();
    {
        // A pulled panel keeps the same local correction at every display
        // size. The pre-solve palette is also used by the paused pose cache.
        ExternalRig rig;
        RigPlan plan;
        plan.targets={"LeftFrontSkirt1_S","RightFrontSkirt1_S"};
        RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        plan.bones.assign(2,{identity,nullptr});
        auto& panel=rig.parts.emplace_back();
        panel.vertices={{0,0,0},{.04f,0,0},{0,.04f,0}};
        panel.skin.assign(3,RigWeight{{1},{0}});
        panel.skin[1].index[0]=1;
        panel.triangles={0,1,2};
        ExternalPanelFit fit;fit.prepare(rig,plan);
        fit.skin.assign(2,identity);
        fit.skin[1][12]=.025f;
        auto base=fit.skin;
        fit.solve();
        assert(fit.contacts);
        auto expected=fit.offset;
        for(float s:{.25f,.727065f,.9763f,1.f,1.042677f,4.f}){
            fit.skin=base;
            for(auto& m:fit.skin)for(int j:{0,5,10,12})m[j]*=s;
            auto raw=fit.skin;
            fit.solve();
            assert(fit.skin==raw&&fit.contacts);
            for(size_t k=0;k<expected.size();++k)for(int j=0;j<3;++j)
                assert(std::abs(fit.offset[k][j]-expected[k][j])<.000001f);
        }
        fit.skin[0]=identity;
        assert(fit.panelScale()==1);
        fit.skin[0]=fit.skin[1];fit.skin[0][5]=2;
        assert(fit.panelScale()==1);
    }
    {
        // The two layers are 1 mm apart at rest. A nearly folded blend
        // compresses them enough to miss the absolute gap tolerance.
        ExternalRig rig;
        RigPlan plan;
        plan.targets={"LeftFrontSkirt1_S","LeftFrontSkirt2_S"};
        RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        plan.bones.assign(2,{identity,nullptr});
        auto& panel=rig.parts.emplace_back();
        panel.vertices={{0,0,.001f},{.04f,0,.001f},{0,.04f,.001f},
                        {0,0,0},{.04f,0,0},{0,.04f,0}};
        panel.skin.assign(3,RigWeight{{1},{0}});
        panel.skin.resize(6,RigWeight{{1},{1}});
        panel.triangles={0,1,2,3,5,4};
        ExternalPanelFit fit;fit.prepare(rig,plan);
        assert(fit.lining.size()==3);
        fit.skin.assign(2,identity);fit.solve();
        assert(!fit.contacts&&!fit.splitBefore&&!fit.splitAfter);
        fit.skin[0][10]=fit.skin[1][10]=.01f;
        fit.skin[0][14]=-.00002f;fit.solve();
        assert(fit.splitBefore==3&&fit.splitAfter==0);
        assert(!fit.flipped&&!fit.remaining);
        auto corrected=fit.offset;
        fit.solve();assert(fit.offset==corrected);
        fit.skin.assign(2,identity);fit.solve();
        for(auto d:fit.offset)assert(d==RigPoint{});
    }
    testRearCollar();
    testJawContour();
    testJawSideFade();
    testPosteriorJaw();
    testSurfaceShadows();
    testHandLight();
    testNapeWeights();
    testCompressedRim();
    testNeckRing();
    testJawSeam();
    testSkinLight();
    for(float sign:{1.f,-1.f}){
        int root[]={1,4,7,10},hinge[]={2,5,8,11},tip[]={3,6,9,12};
        RigPoint base[4]{};
        std::map<int,int> digit;
        for(int i=1;i<=12;++i)digit[i]=(i-1)/3;
        auto fit=[&](ExternalPart part){
            ExternalRig rig;rig.parts={part};
            FingerFit::Surface::fit(rig,digit,13,root,hinge,tip,base,base,base,sign);
            return rig.parts.front();
        };
        ExternalPart p;
        p.vertices={{sign*.018f,.003f,0},{sign*.013f,.006f,0},{sign*.013f,.003f,.003f},
                    {sign*.013f,0,0},{sign*.013f,.003f,-.003f}};
        p.skin.resize(5,RigWeight{{1},{3}});
        p.triangles={0,1,2,0,2,3,0,3,4,0,4,1};
        auto cap=fit(p);
        assert(sign*cap.vertices[0][0]<.018f&&sign*cap.vertices[0][0]>=.01634f);
        assert(cap.triangles==p.triangles&&cap.vertices[3]==p.vertices[3]);
        p.triangles.resize(9);
        assert(fit(p).vertices==p.vertices);
        p.vertices={{sign*.016f,0,0},{sign*.016f,0,.0006f},{sign*.023f,0,0}};
        p.skin={{{.51f,.44f,.05f},{1,4,13}},{{.51f,.44f,.05f},{4,1,13}},{{1},{1}}};
        p.triangles={0,1,2};
        auto web=fit(p);
        assert(std::abs(sign*web.vertices[0][0]-.0144f)<1.e-6f);
        assert(web.vertices[0][0]==web.vertices[1][0]);
        p.vertices[2][0]=sign*.015f;
        assert(fit(p).vertices==p.vertices);
        p.vertices[2][0]=sign*.023f;
        p.skin[1]={{1},{4}};
        assert(fit(p).vertices==p.vertices);
        p.vertices={{sign*.004f,-.004f,0},{sign*.021f,0,0},{sign*.008f,-.003f,.003f}};
        p.skin={{{.54f,.40f,.06f},{2,1,3}},{{1},{2}},{{1},{3}}};
        assert(std::abs(fit(p).vertices[0][1]+.00352f)<1.e-6f);
        p.attachment=ExternalPart::Attachment::Stand;
        assert(fit(p).vertices==p.vertices);
        p.attachment=ExternalPart::Attachment::None;
        p.vertices={{sign*.004f,.004f,0},{sign*.004f,.004f,.007f},
                    {sign*.017f,.003f,0},{0,0,0}};
        p.skin={{{.65f,.25f,.10f},{1,13,4}},{{1},{4}},{{1},{1}},{{1},{13}}};
        p.triangles={0,1,2,0,3,1};
        auto rim=fit(p);
        assert(rim.vertices==p.vertices&&rim.skin[0].weight[0]==.65f);
        assert(std::abs(rim.skin[0].weight[1]-.20f)<1.e-6f);
        assert(std::abs(rim.skin[0].weight[2]-.15f)<1.e-6f);
        p.skin[3].index[0]=14;
        assert(fit(p).skin[0].weight[1]==.25f);
          p.vertices={{sign*.012f,-.002f,0},{sign*.012f,-.007f,.010f},{sign*.019f,0,0}};
          p.skin={{{.70f,.25f,.05f},{1,4,13}},{{.85f,.15f},{4,5}},{{1},{1}}};
          p.triangles={0,1,2};
          auto crease=fit(p);
          assert(std::abs(sign*crease.vertices[0][0]-.01164f)<1.e-6f);
          assert(std::abs(crease.vertices[0][1]+.00194f)<1.e-6f);
          assert(crease.vertices[1]==p.vertices[1]);
          p.skin[1].index[1]=13;
          assert(fit(p).vertices==p.vertices);
    }
    for(float sign:{1.f,-1.f}){
        int root[]={1,3,5,7},hinge[]={2,4,6,8};
        RigPoint base[4]{};
        std::map<int,int> digit{{1,0},{2,0},{3,1},{4,1}};
        ExternalRig rig;
        ExternalPart part;
        RigWeight tight{{.47f,.03f,.04f,.46f},{1,2,9,3}};
        RigWeight strip{{.60f,.24f,.12f,.04f},{1,3,9,2}};
        RigWeight dorsal{{.65f,.35f},{1,2}};
        part.vertices={{sign*.016f,0,0},{sign*.016f,0,.0006f},{sign*.022f,0,0},
                       {sign*.006f,0,0},{sign*.006f,0,.003f},{sign*.031f,.009f,0},
                       {sign*.016f,0,0},{sign*.016f,0,.002f}};
        part.skin={tight,{{.70f,.25f,.05f},{3,1,9}},{{.89f,.06f,.05f},{1,3,2}},
                   strip,{{1},{3}},dorsal,tight,tight};
        part.triangles={0,1,2,3,4,5,6,2,7};
        rig.parts={part,part};
        rig.parts.back().attachment=ExternalPart::Attachment::Stand;
        FingerFit::conditionCreases(rig,digit,root,hinge,9,base,sign);
        const auto& w=rig.parts.front().skin;
        assert(std::abs(w[0].weight[0]-.5085f)<1.e-6f&&w[0].weight[3]==.45f);
        assert(w[0].index[1]==2&&std::abs(w[0].weight[1]-.0015f)<1.e-6f);
        assert(std::abs(w[1].weight[1]-.29f)<1.e-6f);
        assert(w[1].weight[2]==.05f&&w[1].index[0]==3);
        assert(std::abs(w[2].weight[1]-.081f)<1.e-6f&&w[2].weight[2]==.05f);
        auto same=[](const RigWeight& a,const RigWeight& b){
            return std::equal(a.weight,a.weight+4,b.weight)&&std::equal(a.index,a.index+4,b.index);
        };
        assert(same(w[6],w[0])&&same(w[7],tight));
        assert(std::abs(w[3].weight[2]-.03f)<1.e-6f);
        assert(std::abs(w[3].weight[0]/w[3].weight[1]-2.5f)<1.e-5f);
        assert(std::abs(w[5].weight[1]-.3535f)<1.e-6f);
        assert(same(rig.parts.back().skin[0],tight));
        for(auto& row:w){
            float mass=0;
            for(float f:row.weight){assert(f>=0);mass+=f;}
            assert(std::abs(mass-1.f)<1.e-6f);
        }
    }
    for(float sign:{1.f,-1.f}){
        std::string side=sign<0?"Left":"Right";
        ExternalRig rig;ExternalPart p;
        p.vertices={{sign*.11f,1.26f,0},{sign*.11f,1.26f,0},{sign*.29f,1.26f,0}};
        p.skin={{{.8f,.2f},{1,4}},{{.8f,.2f},{1,4}},{{1.f},{2}}};
        rig.parts={p,p};rig.parts[1].attachment=ExternalPart::Attachment::Stand;
        FitShoulderBand(rig,{{side+"Shoulder",1},{side+"Arm",2},{side+"Arm_Roll_H",3}},
                            {{side+"Arm",{sign*.11f,1.26f,0}},{side+"ForeArm",{sign*.32f,1.26f,0}}});
        auto& a=rig.parts[0].skin;
        assert(a[0].weight[0]<.8f&&a[0].weight[0]==a[1].weight[0]);
        assert(a[0].index[1]==4&&a[0].weight[1]==.2f&&a[0].index[2]==2);
        assert(a[2].weight[0]==1&&rig.parts[1].skin[0].weight[0]==.8f);
        assert(rig.parts[0].shoulderContact.empty()); // The original roll fit stays authoritative.
    }
    // A rigid torso/arm cut with no roll helper, duplicated at a UV cut.
    for(float sign:{-1.f,1.f}){
        std::string side=sign<0?"Left":"Right";
        ExternalRig rig;
        ExternalPart p;
        p.vertices={{sign*.110f,1.216f,-.024f},{sign*.127f,1.232f,-.030f},
                    {sign*.125f,1.241f,-.018f}};
        p.skin={{{1.f},{0}},{{1.f},{2}},{{1.f},{2}}};
        p.triangles={0,1,2};
        rig.parts={p,p,p};
        rig.parts.back().attachment=ExternalPart::Attachment::Stand;
        FitShoulderBand(rig,{{"Spine2",0},{side+"Shoulder",1},{side+"Arm",2}},
                            {{side+"Shoulder",{sign*.016f,1.265f,-.022f}},
                             {side+"Arm",{sign*.112f,1.265f,-.022f}},
                             {side+"ForeArm",{sign*.323f,1.265f,-.022f}}});
        bool shared=false;
        for(size_t j=0;j<p.vertices.size();++j){
            auto& a=rig.parts[0].skin[j];
            auto& b=rig.parts[1].skin[j];
            auto& prior=rig.parts[0].contactWeights(j);
            float sum=0;
            for(int k=0;k<4;++k){
                assert(prior.index[k]==p.skin[j].index[k]&&prior.weight[k]==p.skin[j].weight[k]);
                assert(a.weight[k]==b.weight[k]&&a.index[k]==b.index[k]);
                assert(a.weight[k]>=0&&a.index[k]>=0&&a.index[k]<=2);
                sum+=a.weight[k];
                if(a.index[k]==1&&a.weight[k]>.05f)shared=true;
            }
            assert(std::abs(sum-1.f)<1.e-6f&&rig.parts.back().skin[j].weight[0]==1.f);
            assert(rig.parts[0].vertices[j]==p.vertices[j]);
        }
        assert(shared&&!rig.parts[0].shoulderContact.empty()&&rig.parts.back().shoulderContact.empty());
        ExternalPart split;
        for(size_t j=p.skin.size();j-->0;)split.appendSkin(rig.parts[0],j);
        for(size_t j=0;j<split.skin.size();++j){
            auto source=p.skin.size()-j-1;
            assert(split.contactWeights(j).weight[0]==p.skin[source].weight[0]);
            assert(split.skin[j].weight[0]==rig.parts[0].skin[source].weight[0]);
        }
    }
    assert(CutoutHint("Opacity_01","atlas")&&CutoutHint("body","trim02CUT"));
    assert(!CutoutHint("Hair","packed"));
    {
        using Pixel=std::array<unsigned char,4>;
        std::array<Pixel,128> atlas;
        atlas.fill({32,24,16,255});
        atlas[0]={0,0,0,255};atlas[1]={32,24,16,0};atlas[2]={128,60,40,255};
        atlas[3]={242,185,166,210};atlas[4]={16,32,8,175};
        auto before=atlas;
        assert(FitDarkFabric(reinterpret_cast<unsigned char*>(atlas.data()),atlas.size())==124);
        for(int i=0;i<4;++i)assert(atlas[i]==before[i]);
        assert(atlas[4]==Pixel({25,50,13,175}));
        assert(atlas[5]==Pixel({50,38,25,255}));
        atlas.fill({240,180,160,255});
        atlas[0]={25,15,10,255};
        before=atlas;
        assert(!FitDarkFabric(reinterpret_cast<unsigned char*>(atlas.data()),atlas.size())&&atlas==before);
    }
    unsigned char maskPixels[16]{};
    assert(!HasCoverageMask(maskPixels,4));
    maskPixels[3]=maskPixels[7]=255;
    assert(HasCoverageMask(maskPixels,4));
    {
        unsigned char row[24]{180,100,30,255, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 1,2,3,0};
        assert(PadCutoutEdges(row,6,1)==3);
        for(int j=0;j<4;++j){
            assert(row[4*j]==180&&row[4*j+1]==100&&row[4*j+2]==30);
            assert(row[4*j+3]==(j?0:255));
        }
        assert(row[16]==0&&row[20]==1&&PadCutoutEdges(row,6,1)==0);
        unsigned char edge[16]{1,2,3,64, 255,255,255,255, 0,0,0,0, 1,2,3,0};
        assert(!PadCutoutEdges(edge,2,2)&&edge[3]==64&&edge[8]==0);
    }
    {
        ExternalPart neck;
        neck.neckSurface=true;
        neck.vertices={{0,1.29f,0},{.03f,1.29f,0},{0,1.37f,0}};
        neck.triangles={0,1,2};
        neck.uv={{0,0},{1,0},{0,1}};
        auto mask=ThroatField(neck,1.35f);
        assert(mask.size()==256*256&&mask[256*8+8]==0&&mask[256*220+8]>.99f);
        assert(mask[256*125+8]>0&&mask[256*125+8]<1);
        neck.neckSurface=false;assert(ThroatField(neck,1.35f).empty());
    }
    using GripChannels::resolve;
    {
        RigWeight pad{{.8f,.15f,.05f},{3,0,2}};
        auto original=pad;
        FingerFit::releasePad(pad,0,2,3,-.001f);
        assert(pad.weight[1]==original.weight[1]);
        FingerFit::releasePad(pad,0,2,3,.005f);
        assert(std::abs(pad.weight[0]-.95f)<1.e-6f&&pad.index[1]==2);
        assert(pad.weight[1]==.05f&&pad.weight[2]==0);
        pad=original;
        pad.index[2]=4;
        FingerFit::releasePad(pad,0,2,3,.005f);
        assert(pad.weight[0]==.8f&&pad.weight[1]==.15f);
    }
    using GripChannels::Mix;
    assert((resolve({1,0},true)==Mix{100,0}));
    assert((resolve({.25f,.75f},true)==Mix{25,75}));
    assert((resolve({0,1},true)==Mix{0,100}));
    assert((resolve({1,1},true)==Mix{50,50}));
    assert((resolve({1,0},false)==Mix{}));
    assert((resolve({NAN,-1},true)==Mix{}));
    assert(GripChannels::travel({.020f,0,0},{.017f,0,0})==1.f);
    assert(GripChannels::travel({.015f,0,0},{.014f,0,0})==0.f);
    auto limit=GripChannels::travel({.018f,0,0},{.013f,0,0});
    assert(limit>.4f&&limit<.5f);
    // Two close finger roots share mass only if a triangle spans the web.
    for(int sign:{-1,1}){
        {
            int roots[]{1,4,7,10};
            RigPoint base[]={{sign*.50f,0,0},{sign*.50f,0,-.014f},
                             {sign*.50f,0,-.028f},{sign*.50f,0,-.042f}};
            ExternalPart web;
            web.vertices={{sign*.515f,0,-.006f},{sign*.515f,0,-.008f},{sign*.524f,0,0}};
            web.skin={{{.94f,.05f,.01f},{1,4,0}},{{.94f,.05f,.01f},{4,1,0}},{{1},{1}}};
            web.triangles={0,1,2,2,1,0};
            ExternalRig r;r.parts={web,web};
            RigPoint middle[4];
            for(int i=0;i<4;++i){middle[i]=base[i];middle[i][0]+=sign*.032f;}
            auto extended=r;
            FingerFit::balanceWeb(extended,{{1,0},{4,1},{7,2},{10,3}},roots,base,float(sign),middle);
            FingerFit::balanceWeb(r,{{1,0},{4,1},{7,2},{10,3}},roots,base,float(sign));
            for(int i:{0,1}){
                const auto& w=extended.parts[0].skin[i];
                assert(w.weight[1]>r.parts[0].skin[i].weight[1]);
                assert(w.weight[1]==extended.parts[1].skin[i].weight[1]);
                assert(w.weight[2]==.01f&&std::abs(w.weight[0]+w.weight[1]-.99f)<1.e-6f);
            }
            for(auto& p:r.parts){
                assert(p.vertices==web.vertices);
                for(int j:{0,1}){
                    auto& v=p.skin[j];
                    assert(v.weight[1]>.05f&&v.weight[2]==.01f&&v.weight[3]==0);
                    assert(std::abs(v.weight[0]+v.weight[1]-.99f)<1.e-6f);
                    assert(v.weight[1]==r.parts[0].skin[j].weight[1]);
                }
                assert(p.skin[2].weight[0]==1.f);
            }
            // The middle vertex also supports the ring finger. Preserve
            // its original balance when testing the extended index pose.
            web.skin[1]={{.85f,.05f,.09f,.01f},{4,1,7,0}};
            r.parts={web};extended=r;
            FingerFit::balanceWeb(r,{{1,0},{4,1},{7,2},{10,3}},roots,base,float(sign));
            FingerFit::balanceWeb(extended,{{1,0},{4,1},{7,2},{10,3}},roots,base,float(sign),middle);
            for(int k=0;k<4;++k)
                assert(extended.parts[0].skin[1].weight[k]==r.parts[0].skin[1].weight[k]);
        }
        std::string hand=sign<0?"LeftHand":"RightHand";
        std::map<std::string,int> ids{{hand,0}};
        std::map<std::string,RigPoint> pivots;
        ExternalPart p;
        int d=0;
        for(std::string name:{"Index","Middle","Ring","Pinky"}){
            for(int j=1;j<=3;++j){
                auto key=hand+name+std::to_string(j);
                ids[key]=3*d+j;
                pivots[key]={sign*(.48f+.02f*j),0,-.014f*d};
            }
            for(int i=0;i<12;++i){
                p.vertices.push_back({sign*(.54f+.001f*i),i%2?.005f:-.004f,-.014f*d});
                p.skin.push_back({{1},{3*d+3}});
            }
            ++d;
        }
        // A thick pad beneath an already raised dorsal surface keeps
        // its upward displacement in the grip, on both hands.
        {
            ExternalRig model;model.parts={p};
            auto& part=model.parts.front();
            for(int j=24;j<36;++j){
                part.vertices[j][1]=j%2?.007f:-.007f;
                part.skin[j]={{.7f,.3f},{9,8}};
            }
            FingerFit::refine(model,ids,pivots);
            assert(part.vertices[35][1]==.007f);
            assert(part.morphs.front().delta[35][1]>0);
            assert(part.vertices[34][1]>-.007f);
        }
        // Probe inside the web, and separately beyond the half-phalanx cutoff.
        p.vertices.insert(p.vertices.end(),{{sign*.505f,0,-.006f},{sign*.505f,0,-.008f},
                                             {sign*.517f,0,-.006f},{sign*.51f,0,-.007f}});
        p.skin.insert(p.skin.end(),{{{1},{1}},{{1},{4}},{{1},{1}},{{.8f,.2f},{1,13}}});
        for(bool joined:{false,true}){
            ExternalRig rig;rig.parts={p,p};
            if(joined)rig.parts[0].triangles={48,49,50};
            rig.parts[1].attachment=ExternalPart::Attachment::Stand;
            FingerFit::refine(rig,ids,pivots);
            auto& part=rig.parts[0];
            assert(rig.parts[1].vertices==p.vertices);
            assert(part.vertices==p.vertices&&part.morphs.size()==3);
            assert(part.morphs[0].name==GripChannels::names[sign>0]);
            assert(part.morphs[0].delta[0][1]+part.morphs[1].delta[0][1]<0);
            assert(part.morphs[1].delta[11][1]<=-.004f&&part.morphs[0].delta[51]==RigPoint{});
            assert(rig.parts[1].morphs.empty());
            assert(part.skin[51].weight[1]==.2f&&part.vertices[51]==p.vertices[51]);
            auto& w=part.skin[48];
            assert(part.skin[50].weight[0]==1);
            assert(joined?(w.index[1]==4&&w.weight[1]>0):w.weight[0]==1);
            assert(w.weight[0]>w.weight[1]&&std::abs(w.weight[0]+w.weight[1]-1)<1.e-6f);
        }
          // A high web is allowed only with a short, connected proximal edge.
          // The same positions without an edge or with an unrelated neighbor
          // must not transfer mass. The crease itself stays isolated.
          for(int variant=0;variant<5;++variant){
              ExternalRig model;model.parts={p};
              auto& part=model.parts.front();
              part.vertices[48][0]=part.vertices[49][0]=sign*(variant==4?.516f:.512f);
              if(variant==1)part.vertices[49][2]=-.012f;
              if(variant==2)part.skin[49].index[0]=7;
              if(variant!=3)part.triangles={48,49,50};
              FingerFit::refine(model,ids,pivots);
              auto& w=part.skin[48];
              if(!variant)assert(w.index[1]==4&&w.weight[1]>0&&w.weight[1]<w.weight[0]);
              else assert(w.weight[0]==1.f);
              assert(part.skin[50].weight[0]==1.f);
          }
    }
    for(int sign:{-1,1}){
        std::string hand=sign<0?"LeftHand":"RightHand";
        std::map<std::string,int> ids;
        std::map<std::string,RigPoint> pivots;
        float x[]={.50f,.55f,.578f,.595f};
        for(int j=0;j<4;++j){
            auto key=j?hand+"Ring"+std::to_string(j):hand;
            ids[key]=j;
            pivots[key]={sign*x[j],0,0};
        }
        ExternalPart part;
        part.vertices={{sign*.558f,.010f,0},{sign*.579f,.010f,0},
                       {sign*.578f,.009f,.003f},{sign*.558f,.010f,.002f}};
        part.skin={{{.73f,.22f,.05f},{1,0,2}},{{.52f,.48f},{1,2}},
                   {{.51f,.49f},{1,2}},{{1},{4}}};
        part.triangles={0,1,2};
        {
            ExternalRig model;
            ExternalPart pad;
            for(int j=0;j<12;++j){
                pad.vertices.push_back({sign*(.596f+.001f*j),j%2?.009f:-.001f,0});
                pad.skin.push_back({{1},{3}});
            }
            model.parts={pad,pad};
            model.parts[1].attachment=ExternalPart::Attachment::Stand;
            FingerFit::fit(model,ids,pivots);
            assert(model.parts[1].vertices==pad.vertices);
            for(int j=0;j<12;++j){
                const auto& p=model.parts[0].vertices[j];
                assert(p[0]==pad.vertices[j][0]&&p[2]==pad.vertices[j][2]);
                assert(std::abs(pad.vertices[j][1]-p[1]-.0035f)<1.e-6f);
            }
        }
        for(bool web:{false,true}){
            ExternalRig rig;rig.parts={part};
            if(web)rig.parts[0].triangles.insert(rig.parts[0].triangles.end(),{0,3,1});
            FingerFit::fit(rig,ids,pivots);
            auto& w=rig.parts[0].skin[0];
            auto influence=[&](int id){
                float sum=0;
                for(int j=0;j<4;++j)if(w.index[j]==id)sum+=w.weight[j];
                return sum;
            };
            assert(web?influence(0)==.22f:influence(0)<.22f);
            assert(influence(2)==.05f&&std::abs(influence(0)+influence(1)-.95f)<1.e-6f);
            assert(rig.parts[0].vertices==part.vertices);
        }
    }
    for(int sign:{-1,1}){
        std::string hand=sign<0?"LeftHand":"RightHand";
        std::map<std::string,int> ids;
        std::map<std::string,RigPoint> pivots;
        for(int j=0;j<4;++j){
            auto key=j?hand+"Index"+std::to_string(j):hand;
            ids[key]=j;
            pivots[key]={sign*(.5f+.02f*j),0,0};
        }
        ExternalPart part;
        for(float dx:{-.002f,.002f,.005f,-.002f,.002f,.005f})
            part.vertices.push_back({sign*(.54f+dx),.008f,dx==.005f?.002f:0.f});
        part.skin={{{1},{1}},{{1},{2}},{{.9f,.1f},{2,0}},
                   {{1},{1}},{{.8f,.2f},{2,4}},{{1},{4}}};
        part.triangles={0,1,2,3,4,5};
        ExternalRig rig;rig.parts={part,part};
        rig.parts[1].attachment=ExternalPart::Attachment::Stand;
        auto missing=ids;missing.erase(hand+"Index3");
        FingerFit::fit(rig,missing,pivots);
        assert(rig.parts[0].skin[0].weight[0]==1);
        FingerFit::fit(rig,ids,pivots);
        auto& w=rig.parts[0].skin;
        assert(rig.parts[0].vertices==part.vertices&&rig.parts[1].skin[0].weight[0]==1);
        assert(w[0].weight[0]<1&&w[0].weight[0]==w[3].weight[0]);
        assert(w[4].weight[1]==.2f&&w[4].index[1]==4&&w[5].weight[0]==1);
        for(int i:{0,1,2,3}){
            float sum=0,palm=0;
            for(int j=0;j<4;++j){
                assert(w[i].weight[j]>=0&&w[i].index[j]<=2);
                sum+=w[i].weight[j];
                if(!w[i].index[j])palm+=w[i].weight[j];
            }
            assert(std::abs(sum-1.f)<1.e-6f&&palm==(i==2?.1f:0.f));
        }
    }
    {
        ThumbBind bind({0,0,0},{.025f,0,0},{0,0,0},{.025f,.006f,0});
        RigPoint a{.0125f,0,0},b{.0125f,.006f,0},before=a;
        bind.apply(a,before,0);bind.apply(b,before,1);
        assert(a[1]>0&&b[1]>a[1]&&b[1]-a[1]<.003f);
        ThumbBind invalid({},{},{},{.05f,0,0});
        invalid.apply(before,b,1);assert(before[1]==0);
    }
    for(int sign:{-1,1}){
        std::string side=sign<0?"LeftHandThumb":"RightHandThumb";
        std::map<std::string,int> ids;
        std::map<std::string,RigPoint> pivots;
        for(int j=1;j<=3;++j){
            auto name=side+std::to_string(j);ids[name]=j;
            pivots[name]={sign*.020f*j,-.015f*j,0};
        }
        ExternalRig rig;
        ExternalPart part;
        part.vertices={pivots[side+"2"],pivots[side+"3"],pivots[side+"2"],{sign*.08f,-.06f,0},pivots[side+"3"]};
        part.skin={{{1},{1}},{{1},{3}},{{.8f,.2f},{1,4}},{{1},{3}},{{.75f,.25f},{2,1}}};
        rig.parts={part,part};rig.parts[1].attachment=ExternalPart::Attachment::Stand;
        auto missing=ids;missing.erase(side+"3");
        FitThumbCreases(rig,missing,pivots);
        assert(rig.parts[0].skin[1].weight[0]==1);
        FitThumbCreases(rig,ids,pivots);
        auto& fit=rig.parts[0];
        assert(fit.vertices==part.vertices&&rig.parts[1].skin[1].weight[0]==1);
        assert(fit.skin[0].index[0]==1&&fit.skin[0].weight[0]==1);
        assert(fit.skin[1].index[0]==3&&fit.skin[1].index[1]==2);
        auto& w=fit.skin[1];
        assert(std::abs(w.weight[0]-.55f)<1.e-5f&&std::abs(w.weight[1]-.45f)<1.e-5f);
        assert(fit.skin[4].index[2]==1&&fit.skin[4].weight[2]==.25f);
        assert(fit.skin[2].index[1]==4&&fit.skin[2].weight[1]==.2f);
        assert(fit.skin[3].index[0]==3&&fit.skin[3].weight[0]==1);
    }
    {
        ExternalPart face;
        face.vertices={{0,1.32f,.065f},{.032f,1.33f,.05f},{0,1.38f,.09f}};
        face.uv={{.5f,.08f},{.32f,.11f},{.5f,.4f}};
        face.normals.assign(3,{0,-.75f,.66f});
        auto mask=ChinField(face);
        assert(mask.size()==128*128&&mask[14*128+41]>.9f&&mask[51*128+64]==0);
        face.vertices.push_back({-.054f,1.346f,.045f});
        face.uv.push_back({.80f,.14f});face.normals.push_back({0,-.75f,.66f});
        mask=ChinField(face);
        assert(mask[18*128+102]>.9f&&mask[51*128+64]==0);
        face.uv.clear();assert(ChinField(face).empty());
    }
    {
        ExternalPanelFit fit;
        for(float z:{.1f,.098f})for(RigPoint p:std::array<RigPoint,3>{{{0,.7f,z},{.02f,.7f,z},{0,.72f,z}}})
            fit.cloth.push_back({p,{}});
        fit.mobility.assign(6,1);fit.faces={{0,1,2},{3,5,4}};
        fit.pairLining();assert(fit.lining.size()==3);
        fit.lining.clear();fit.faces[1]={3,4,5};fit.pairLining();assert(fit.lining.empty());
    }
    {
        // Pull the same corner of two opposite layers, then return to rest.
        // This exercises length projection and lining registration together.
        RigPlan plan;plan.targets={"LeftFrontSkirt1_S","LeftFrontSkirt2_S"};
        plan.bones.resize(2);
        ExternalRig rig;auto& panel=rig.parts.emplace_back();
        for(float z:{.1f,.098f}){
            panel.vertices.insert(panel.vertices.end(),{{0,.7f,z},{.02f,.7f,z},{0,.72f,z}});
            for(int id:{0,0,1})panel.skin.push_back(RigWeight{{1},{id}});
        }
        panel.triangles={0,1,2,3,5,4};
        ExternalPanelFit fit;fit.prepare(rig,plan);
        assert(fit.lining.size()==3);
        RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        fit.skin.assign(2,identity);fit.skin[1][13]=.15f;fit.solve();
        assert(fit.worst>.12f&&fit.result<.02f&&!fit.flipped&&!fit.splitAfter);
        for(auto [a,b,gap]:fit.lining){
            auto error=fit.sub(fit.sub(fit.posed[a],fit.posed[b]),gap);
            assert(fit.dot(error,error)<1.e-8f);
        }
        auto prior=fit.offset;fit.solve();assert(fit.offset==prior);
        fit.skin[1]=identity;fit.solve();
        for(auto d:fit.offset)assert(d==RigPoint{});
    }
    {
        ExternalTorso body;body.points={{0,0,0},{1,0,0},{0,1,0}};
        for(auto p:body.points)body.samples.push_back({p,{}});
        body.shell={{0,1,2}};body.build(0,1);
        body.moved={{.1f,.1f,-.1f},{.1f,.2f,.1f},{.2f,.1f,.1f}};
        body.shift.resize(3);auto tri=body.shell[0];
        assert(body.hit(0,tri,body.bounds(body.moved,tri),0,1));
        for(auto& p:body.points)p[2]=.2f;
        body.refit(0);assert(!body.hit(0,tri,body.bounds(body.moved,tri),0,1));
        ExternalCloth cloth;
        RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        cloth.skin={identity};cloth.blend.assign(3,identity);cloth.offset.resize(3);
        for(auto& sample:body.samples)sample.w=RigWeight{{1},{0}};
        for(auto p:body.moved){
            p[2]*=.02f;
            cloth.cloth.push_back({p,{}});
        }
        body.locks={tri};body.adjacent.assign(3,{0});
        auto move=[&](size_t i,RigPoint delta){
            cloth.offset[i]=cloth.add(cloth.offset[i],delta);
            return cloth.add(cloth.cloth[i].rest,cloth.offset[i]);
        };
        body.solve(cloth,1,move);
        assert(body.rawHits==1&&!body.remainingHits&&cloth.offset[0][2]>.002f);
        cloth.skin[0][14]=.02f;cloth.offset.assign(3,{});
        body.solve(cloth,1,move);
        assert(body.rawHits==1&&!body.remainingHits&&cloth.offset[0]==RigPoint{});
    }
    {
        // Differentiate arm skin, trunk and head skin even
        // when they occupy identical positions.
        RigPlan plan;plan.targets={"Spine1","LeftForeArm","Head"};
        ExternalRig rig;rig.parts.resize(3);
        ExternalCloth cloth;cloth.parts.resize(3);cloth.cloth.resize(3);
        for(size_t i=0;i<3;i++){
            auto& p=rig.parts[i];
            p.vertices={{0,1.1f,0},{.03f,1.1f,0},{0,1.12f,0}};
            p.triangles={0,1,2};
            p.skin.assign(3,RigWeight{{1},{int(i)}});
        }
        ExternalTorso chest,arms;chest.locks=arms.locks={{0,1,2}};
        chest.prepare(rig,plan,cloth,1.2f,1);
        arms.prepare(rig,plan,cloth,1.2f,1,true);
        assert(chest.shell.size()==1&&arms.shell.size()==1);
        assert(chest.samples[0].w.index[0]==0&&arms.samples[0].w.index[0]==1);
    }
    {
        ExternalRig rig;rig.parts.resize(2);
        auto& face=rig.parts[0];face.meshName="face";face.texture="face.png";
        face.vertices={{0,0,0},{1,0,0},{0,1,0},{0,0,1}};face.triangles={0,1,2,2,1,3};
        auto& inside=rig.parts[1];inside=face;inside.meshName="mouth_inner";inside.triangles={3,1,2};
        assert(DuplicateCavities(rig)==std::set<size_t>{1});
        inside.texture="different.png";assert(DuplicateCavities(rig).empty());
        inside.texture=face.texture;inside.vertices[3][1]=.00001f;
        assert(DuplicateCavities(rig).empty());
    }
    {
        RigPlan plan;plan.targets={"Hips","LeftFrontSkirt3_S"};plan.bones.resize(2);
        ExternalRig rig;auto& panel=rig.parts.emplace_back();
        panel.vertices={{0,0,0},{.03f,0,0},{.015f,-.03f,0}};
        panel.triangles={0,1,2};panel.skin={{{1},{0}},{{1},{0}},{{1},{1}}};
        ExternalPanelFit fit;fit.prepare(rig,plan);
        RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        fit.skin.assign(2,identity);fit.solve();assert(!fit.contacts);
        fit.skin[1][13]=-.105f;fit.solve();
        assert(fit.contacts==1&&fit.result<.001f&&fit.worst>.08f);
        assert(fit.checked==2&&!fit.flipped);
        auto last=fit.offset;fit.solve();assert(last==fit.offset);
        fit.skin[1]=identity;fit.solve();assert(!fit.contacts);
        auto tip=fit.parts[0].links.at(0).second;
        fit.offset[tip]={0,.06f,0};
        assert(fit.orient(&fit.mobility));
        for(size_t i=0;i<fit.offset.size();++i)if(i!=tip)assert(fit.offset[i]==RigPoint{});
        assert(fit.offset[tip][1]<.03f);
    }
    {
        ExternalRig rig;
        RigPlan plan;
        plan.targets={"LeftArm","RightArm","LeftForeArm","Head"};
        RigMatrix identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        for(float x:{-.112f,.112f,-.32f,0.f}){
            auto m=identity;m[12]=-x;m[13]=-1.2f;
            plan.bones.push_back({m,nullptr});
        }
        auto& body=rig.parts.emplace_back();
        for(int i=0;i<24;++i){
            body.vertices.push_back({-.16f-.004f*i,1.2f,.027f});
            body.skin.push_back({{1},{0}});
        }
        auto& hair=rig.parts.emplace_back();
        hair.meshName="hair";
        hair.vertices={{-.20f,1.15f,0},{-.19f,1.15f,0},{-.20f,1.15f,0},{-.21f,1.15f,0}};
        hair.triangles={0,1,3};hair.skin.assign(4,RigWeight{{1},{3}});
        ExternalStrands s;s.prepare(rig,plan);
        assert(s.cloth.size()==3&&s.arms.size()==1&&s.parts[1].links.size()==4);
        s.skin.assign(4,identity);s.solve();assert(!s.contacts);
        s.skin[3][13]=.037f;s.solve();
        assert(s.contacts==3&&s.rawDeep==3&&s.remainingDeep==0&&s.peak<.023f);
        auto moved=s.offset;s.solve();assert(moved==s.offset);
        s.skin[3]=identity;s.solve();assert(!s.contacts&&s.offset[0]==RigPoint{});
        rig.fixedHair=true;ExternalStrands skip;skip.prepare(rig,plan);assert(skip.used.empty());
        // The cuff crosses a lock 50 mm below the arm, outside the
        // 27 mm capsule. No raised arm or deep penetration is required.
        rig.fixedHair=false;
        auto& sleeve=rig.parts[0];
        sleeve.vertices.insert(sleeve.vertices.end(),{{-.201f,1.14f,.003f},
            {-.201f,1.17f,.003f},{-.18f,1.16f,.003f}});
        sleeve.skin.resize(27,RigWeight{{1},{0}});
        sleeve.triangles={24,25,26};
        hair.vertices[3][2]=.012f;
        ExternalStrands edge;edge.prepare(rig,plan);
        edge.skin.assign(4,identity);edge.solve();
        assert(!edge.rawDeep&&edge.sleeves.rawHits==1&&!edge.sleeves.remainingHits);
        auto corrected=edge.offset;edge.solve();assert(corrected==edge.offset);
        edge.skin[3][13]=-.10f;edge.solve();
        for(auto d:edge.offset)assert(d==RigPoint{});
        // The same lock crosses a thick outer layer in bind pose, but
        // hangs freely with the thin layer. Preserve the clear outfit.
        hair.vertices={{-.01f,1.08f,-.08f},{.01f,1.08f,-.08f},
                       {-.01f,1.08f,-.08f},{0,1.11f,-.12f}};
        plan.targets.push_back("Spine2");plan.bones.push_back({identity,nullptr});
        auto& coat=rig.parts.emplace_back();
        coat.vertices={{-.07f,1.05f,-.097f},{.07f,1.05f,-.097f},{0,1.15f,-.097f}};
        coat.skin.assign(3,RigWeight{{1},{4}});coat.triangles={0,1,2};
        ExternalStrands thick;thick.prepare(rig,plan);
        thick.skin.assign(5,identity);thick.solve();
        assert(thick.torso.splitPatches&&thick.rearClearance.at(0)>0&&!thick.torso.remainingHits);
        auto adjusted=thick.offset;thick.solve();assert(adjusted==thick.offset);
        for(auto& v:coat.vertices)v[2]=-.05f;
        ExternalStrands thin;thin.prepare(rig,plan);
        thin.skin.assign(5,identity);thin.solve();
        assert(!thin.torso.splitPatches&&thin.sleeves.splitPatches);
        for(auto d:thin.offset)assert(d==RigPoint{});
    }
    {
        ExternalRig rig;rig.profile="SCSP";
        rig.bones={"Streamer_A0","Streamer_A1","Streamer_B0","Streamer_C0"};
        rig.parents={"Hips","Streamer_A0","LeftFoot","Streamer_C0"};
        rig.origins={{-.05f,.91f,-.10f},{.04f,.44f,.03f},{},{}};
        std::map<std::string,size_t> index;
        for(size_t i=0;i<rig.bones.size();++i)index.emplace(rig.bones[i],i);
        std::map<std::string,RigPoint> target{{"Hips",{}},{"LeftBackCloth1_S",{}},{"RightFrontCloth1_S",{}}};
        auto binding=[&](size_t i){return WaistStreamerBinding(rig,i,index,target,[](RigPoint p){return p;});};
        assert(binding(0)=="LeftBackCloth1_S"&&binding(1)==binding(0));
        assert(binding(2).empty()&&binding(3).empty());
        target.erase("LeftBackCloth1_S");
        assert(binding(1)=="Hips");
    }
    {
        ExternalSole sole;
        for(float x:{-.03f,0.f,.03f})sole.samples.push_back({{x,0,-.06f},false});
        assert(!sole.supported(0,.1f));
        for(float x:{-.04f,0.f,.04f})sole.samples.push_back({{x,.002f,.08f},true});
        assert(sole.supported(0,.1f));
        sole.samples.push_back({{0,-.02f,-.08f},false});
        assert(!sole.supported(-.02f,.1f));
        assert(ExternalSole::shinShare(.07f,.1f,.08f)==0);
        assert(ExternalSole::shinShare(.18f,.1f,.05f)==0);
        assert(ExternalSole::shinShare(.18f,.1f,.08f)>.4f);
    }
    FaceLightReference field;
    std::vector<RigPoint> positions(150,{0,1.333f,.08f}),normals(150,{0,-.2f,.98f});
    positions.front()[1]=1.3f;
    std::set<int> skin;
    for(int i=0;i<150;++i)skin.insert(i);
    assert(field.prepare(positions,normals,skin));
    RigPoint v{};
    assert(field.lookup(0,0,v)&&v[1]<-.19f&&v[2]>.97f);
    assert(!field.lookup(.07f,0,v));
    assert(!field.prepare(positions,normals,{}));
    ExternalPart ink;
    ink.meshName="faceline";
    ink.vertices={{-.05f,1,0},{-.02f,1,0},{-.04f,1.01f,0},{.05f,1,0},{.02f,1,0},{.04f,1.01f,0},
                  {0,1.05f,0},{.001f,1.05f,0},{0,1.049f,0}};
    ink.triangles={0,1,2,3,4,5,6,7,8};
    assert(NoseInkTriangles(ink)==std::vector<int>({6,7,8}));
    ink.triangles[0]=7;
    assert(NoseInkTriangles(ink).empty());
    ink.triangles={0,1,2,6,7,8};
    assert(NoseInkTriangles(ink).empty());
    assert(ShellWidth(0xad,3)==0xa3);
    assert(ShellWidth(0xff,0)==0xf0);
    ExternalPart p;
    p.vertices={{0,0,0},{1,0,0},{0,1,0},{0,0,0},{0,1,0},{0,0,1},{0,0,0}};
    p.normals.assign(7,{.7071f,0,.7071f});
    p.normals.back()={0,0,-1};
    p.triangles={0,1,2,3,4,5,6,2,1,0,0,0};
    auto directions=ShellDirections(p);
    assert(directions[0]==directions[3]);
    assert(std::abs(directions[0][0]-.7071f)<.001f);
    assert(directions.back()[2]==-1);
    assert(p.normals[1][0]>.7f);
    {
        // A split skin mesh is eligible even with no cloth or hair flags.
        // Coincident reverse-facing sheets must not cancel or share a sign.
        p.neckSurface=true;
        auto normals=p.normals;
        std::vector<std::array<unsigned char,4>> colors(7,{81,9,0xa0,144});
        assert(BuildOutline(p,colors).tangents.empty());
        colors[0][2]=0xac;colors.back()[2]=0xa7;
        auto saved=colors;
        auto hull=BuildOutline(p,colors);
        assert(hull.active==2&&hull.peak==12&&!hull.rejected);
        assert(hull.tangents.size()==7&&hull.tangents[0][2]>.7f&&hull.tangents[6][2]==-1);
        assert(colors==saved&&p.normals==normals);
        auto smoothed=BuildOutline(p,colors,.65f);
        assert(smoothed.tangents.size()==7&&smoothed.active==2&&colors==saved);
        auto bad=p;
        bad.triangles.clear();bad.normals[0]={};
        auto fallback=BuildOutline(bad,colors);
        assert(fallback.rejected==1&&fallback.active==1&&fallback.peak==7);
        assert(colors[0][2]==0xa0&&colors[0][3]==144);
        p.neckSurface=false;
    }
    {
        ExternalPart fold;
        fold.vertices={{0,0,0},{1,0,0},{0,1,0}};
        fold.triangles={0,1,2};
        fold.normals={{0,0,1},{0,0,-1},{0,0,1}};
        std::vector<std::array<unsigned char,4>> colors(3,{81,9,0xfc,144});
        auto hull=BuildOutline(fold,colors,1.f,true);
        assert(hull.folds==1&&hull.active==2&&hull.peak==12);
        assert(colors[0][2]==0xfc&&colors[1][2]==0xf0&&colors[2][2]==0xfc);
        assert(colors[1][0]==81&&colors[1][1]==9&&colors[1][3]==144);
        fold.triangles={0,2,1};colors[0][2]=colors[2][2]=0xfc;
        auto empty=BuildOutline(fold,colors,1.f,true);
        assert(empty.folds==2&&!empty.active&&!empty.peak&&empty.tangents.empty());
    }
    for(auto source:{"SCSP","MLTD","CGSS","UMA","PMX"}){
        ExternalRig rig;
        rig.profile=source;
        auto& face=rig.parts.emplace_back();
        face.meshName="face";
        face.pmxSurface=ExternalPart::PmxSurface::Face;
        face.vertices={{0,1,.07f},{0,1,.07f},{-.08f,1,0},{.08f,1,0}};
        face.morphs.push_back({"mouth_024",{{0,-.026f,0},{0,0,0},{},{}}});
        face.normals.assign(4,{0,.5f,.8660254f});
        std::vector<RigPoint> fitted;
        assert(FitCentralLight(face,fitted)==2);
        assert(std::abs(fitted[0][1]+.23f)<.001f&&fitted[2]==face.normals[2]);
        auto untuned=face.normals;
        assert(FitCentralLight(face,untuned,nullptr,nullptr,nullptr,0.f)==2&&untuned==face.normals);
        assert(face.normals[0][1]==.5f);
        LipTransition lip;
        assert(lip.fit(rig));
        lip.fitOpening();
        std::map<std::string,float> weights{{"mouth_024",100.f},{"mouth_026",70.f},{"eye_001",100.f},{"mouth_002",30.f}};
        lip.constrain(weights);
        assert(std::abs(weights["mouth_024"]*.26f-19.68f)<.001f);
        assert(weights["mouth_026"]==70&&weights["eye_001"]==100&&weights["mouth_002"]==30);
        auto initialLimit=lip.openingScale;
        lip.fitOpening(.8f);
        assert(std::abs(lip.openingScale-initialLimit*.8f)<.0001f);
        lip.fitOpening(1.5f);
        assert(lip.openingScale==1.f);
        lip.gap[24]=16;lip.fitOpening();
        assert(lip.openingScale==1);
        lip.gap[25]=15;lip.fitOpening();
        weights["mouth_025"]=100;weights["mouth_024"]=100;lip.constrain(weights);
        assert(std::abs(weights["mouth_025"]*.15f-9.44f)<.001f&&weights["mouth_024"]==100);
        weights["mouth_025"]=25;lip.constrain(weights);
        assert(weights["mouth_025"]==25);
        lip.envelope=800;lip.fitOpening();
        assert(lip.openingScale<.8f);
        weights["mouth_025"]=100;lip.gap[25]=6;lip.fitOpening();
        lip.constrain(weights);
        assert(weights["mouth_025"]==100);
        lip.gap[24]=28;lip.headWidthMm=65;lip.fitOpening();
        assert(lip.openingScale==1);
    }
}
