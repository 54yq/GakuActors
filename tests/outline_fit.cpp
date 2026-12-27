#include "ExternalOutline.hpp"
#include "ExternalFabric.hpp"
#include "ExternalLiveSurface.hpp"
#include <cassert>
#include <iostream>

using namespace GakuActors;
using namespace GakuActors::Outline;

static ExternalPart triangle(float side){
    ExternalPart p;
    p.vertices={{0,0,0},{side,0,0},{0,side,0}};
    p.normals.assign(3,{0,0,1});p.uv.resize(3);p.skin.resize(3);
    p.triangles={0,1,2};
    return p;
}
static void coverage(){
    using Json=nlohmann::json;
    Json state={{"mode","clip"},{"cutoff",.5},{"alpha",1},{"cull",0},{"zwrite",1},{"queue",3000},{"outline",false}};
    const std::string clipKey="wingopcity01/acce_shared",pinKey="wingopcity03/acce_shared";
    Json doc={{"surfaces",{{clipKey,state},{pinKey,state},{"veil/dress_lace",state},{"hair/packed",state}}}};
    doc["surfaces"][pinKey]["mode"]="opaque";
    doc["surfaces"][pinKey].erase("outline");
    doc["surfaces"]["veil/dress_lace"]["mode"]="blend";
    auto s=readSurfaces(doc);
    assert(s.size()==3);
    auto clip=route(&s.at(clipKey),true,false);
    assert(clip.clip&&!clip.blend&&!clip.opaqueFabric()&&clip.cutout(false));
    Material authored{.0006f,{.2f,.1f,0,1},false};
    assert(clip.muteShell(true,&authored,false,true)&&clip.source->cutoff==.5f);
    auto pin=route(&s.at(pinKey),false,true);
    assert(pin.opaqueFabric()&&!pin.cutout(true)&&!pin.muteShell(false,&authored,false,true));
    auto veil=route(&s.at("veil/dress_lace"),false,true);
    assert(veil.blend&&!veil.cutout(true)&&!veil.opaqueFabric());
    assert(!veil.blendInk(&authored));
    s.at("veil/dress_lace").outline=true;
    assert(veil.blendInk(&authored)&&!veil.blendInk(nullptr));
    auto optOut=authored;optOut.width=0;
    assert(!veil.blendInk(&optOut)&&pin.noInk(&optOut));
    optOut=authored;optOut.color[3]=0;
    assert(!veil.blendInk(&optOut)&&pin.noInk(&optOut));
    auto legacy=route(nullptr,false,true);
    assert(!legacy.cutout(false)&&legacy.cutout(true)&&legacy.muteShell(true,nullptr,false,true));
    assert(!legacy.muteShell(true,&authored,false,true)&&legacy.muteShell(true,&authored,false,false));
    assert(route(nullptr,true,true).blend&&!route(nullptr,true,true).probe);
    for(auto [key,bad]:std::vector<std::pair<std::string,Json>>{
            {"mode","auto"},{"queue",1e32},{"cull",3},{"zwrite",.5},{"cutoff",-1},{"alpha",nullptr},{"outline",1}}){
        auto invalid=doc;invalid["surfaces"][clipKey][key]=bad;
        assert(readSurfaces(invalid).size()==2);
    }
    // A broad garment triangle is not a reason to widen the source ink.
    Material ink{.0006f,{.2f,.1f,0,1},false};
    Options opt;opt.source=&ink;opt.fabric=opt.authoredFabric=true;
    for(float side:{.001f,.035f}){
        auto p=triangle(side);
        std::vector<Color> colors(3,{0,9,12,144});
        ink.width=.0006f;
        auto result=fit(p,opt,colors);
        assert(result.ink==3&&!result.width&&!result.depth&&colors[0][2]==12);
        ink.width=.0003f;
        fit(p,opt,colors);assert(colors[0][2]==6);
        opt.mask=true;fit(p,opt,colors);assert(colors[0][2]==6);opt.mask=false;
        ink.width=0;fit(p,opt,colors);assert(colors[0][2]==0);
    }
}
static void invariants(){
    auto p=triangle(.002f);
    const auto positions=p.vertices,normals=p.normals;
    Options o;o.fabric=true;
    const Color initial={0,9,0x8c,0x97};
    std::vector<Color> c(3,initial);
    c[1][2]=0xd0;
    auto a=fit(p,o,c);
    assert(a.width==2&&c[0][2]==0x89&&c[1][2]==0xd0);
    assert(c[0][3]==0x97&&c[0][1]==9);
    assert(p.vertices==positions&&p.normals==normals);
    auto q=triangle(.025f);
    q.normals[0]={.5f,.5f,.7071067f};
    c.assign(3,{0,9,12,144});
    a=fit(q,o,c);
    assert((c[0][2]>>4)==1&&(c[1][2]>>4)==0&&a.depth==1);
    assert(c[1][2]==15);
    std::vector<unsigned char> guard{1,0,1};
    o.protect=&guard;
    c.assign(3,initial);fit(p,o,c);
    assert(c[0]==initial&&c[2]==initial&&c[1][2]==0x89);
    o.protect=nullptr;
    o.fabric=false;o.hair=true;
    assert(nativeWidth(true,1)==2&&nativeWidth(true,15)==11);
    Material m{.0018f,{.2f,.1f,0,1},true};
    o.source=&m;o.mask=true;
    c.assign(3,initial);c[0][2]=0;c[1][2]=3;c[2][2]=4;
    a=fit(p,o,c);
    assert(a.ink==2&&!a.width&&!a.depth&&c[0][0]==0&&c[1][2]==3&&c[2][2]==4);
    assert(c[1][0]==0x32&&c[1][1]==9&&c[1][3]==initial[3]);
    o.mask=false;o.fixedWidth=true;
    c.assign(3,initial);fit(q,o,c);assert(c[0][2]==initial[2]);
    m.width=0;a=fit(p,o,c);assert(c[0][2]==0x80);
    assert(a.removedShell(0)&&!a.removedShell(1)&&!Stats{}.removedShell(0));
    assert(!fit(p,o,c).removedShell(0)); // the old pipeline had no ink
    pmx_model::OutlinePart pmx;pmx.valid=pmx.enabled=true;
    pmx.color={1,0,.2f,1};pmx.width=.5f;pmx.scale={0,1,2};
    o={};o.pmx=&pmx;o.fabric=true;
    c.assign(3,initial);fit(p,o,c);
    assert(c[0][2]==0x80&&c[1][2]==0x86&&c[2][2]==0x8c);
    assert(c[1][0]==240&&c[1][1]==0x39&&c[1][3]==initial[3]);
    pmx.enabled=false;fit(p,o,c);assert(c[2][2]==0x80);
    pmx.enabled=true;pmx.color[3]=0;c.assign(3,initial);fit(p,o,c);assert(c[1][2]==0x80);
    pmx.valid=false;c.assign(3,initial);a=fit(p,o,c);assert(c[1][2]==0x89);
    FabricSides sides;ExternalCloth cloth;
    sides.append(p,nullptr,cloth,nullptr,&pmx.scale);
    assert(sides.added==1&&(pmx.scale==std::vector<float>{0,1,2,0,2,1}));
    // A legacy body can start with no outline, before fit has changed any widths.
    assert(Stats{}.removedShell(0,sides.added));
    assert(!Stats{}.removedShell(1,sides.added));
    assert(!Stats{}.removedShell(0,0));
    pmx.valid=true;pmx.enabled=false;pmx.color[3]=1;
    o.pmx=&pmx;c.assign(p.vertices.size(),initial);
    a=fit(p,o,c);
    auto hull=BuildOutline(p,c,1,true);
    assert(a.removedShell(hull.active)&&hull.active==0&&std::size(shellPasses)==4);
    for(auto tag:shellPasses)assert(std::string_view(tag)!="ShadowCaster"&&std::string_view(tag)!="DepthOnly");
    TintMap map;map.pixels.resize(64*64);map.pixels[63*64]={255,0,0,255};
    RGB tint{};assert(map.sample({0,0},tint)&&tint[0]>0&&tint[1]==0);
    assert(!map.sample({.5f,.5f},tint));
    auto tmp=fs::temp_directory_path()/("outline-fit-"+std::to_string(GetCurrentProcessId()));
    if(!fs::create_directory(tmp))throw std::runtime_error("test directory already exists");
    auto path=tmp/"untrusted.outline.json";
    auto parse=[&](const char* str){
        {std::ofstream out(path);out<<str;}
        auto result=read(path.parent_path()/"untrusted.fbx");
        fs::remove(path);return result;
    };
    assert(parse(R"({"version":1,"materials":{"k":{"width":0,"color":[0,0,0,1],"line":false}}})").size()==1);
    assert(parse(R"({"version":1,"materials":{"k":{"width":1,"color":[0,0,0,1],"line":false},"k":{}}})").empty());
    assert(parse(R"({"version":1,"materials":{"k":{"width":1,"color":[1,2,3],"line":false}}})").empty());
    assert(parse(R"({"version":1,"materials":[])").empty());
    fs::remove(tmp);
}
static std::string lower(std::string s){
    for(auto& ch:s)ch=char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}
// Optional read-only audit of staged sidecars against actual exported FBX
// material boundaries. Leave the game, cards and the model library alone.
int wmain(int argc,wchar_t** argv){
    invariants();
    coverage();
    if(argc==1)return 0;
    assert(argc==3);
    size_t maps=0,bindings=0,matched=0,pmxCards=0,disabled=0,models=0,cacheHits=0;
    size_t clips=0,blends=0,solids=0,muted=0,seenSurfaces=0;
    std::map<std::string,size_t> unmatched;
    fs::path root=argv[1],stage=argv[2];
    const bool installed=fs::equivalent(stage,root/"ExternalModels");
    for(auto& f:fs::directory_iterator(root/"External")){
        if(f.path().extension()!=".json")continue;
        auto card=nlohmann::json::parse(std::ifstream(f.path()));
        if(!card.contains("source"))continue;
        auto source=fs::u8path(card.at("source").get<std::string>());
        if(source.extension()==".pmx"){
            pmx_model::OutlineData edges;
            auto rig=pmx_model::read(source,nullptr,nullptr,nullptr,&edges);
            assert(edges.size()==rig.parts.size());
            for(size_t i=0;i<edges.size();++i){
                auto& e=edges[i];auto& p=rig.parts[i];
                assert(e.valid&&p.vertices.size()==e.scale.size());
                std::vector<Color> c(p.vertices.size(),{0,9,12,144});
                Options o;o.pmx=&e;
                fit(p,o,c);
                if(!e.enabled){
                    ++disabled;
                    for(auto v:c)assert(!(v[2]&15));
                }
            }
            ++pmxCards;
        }else if(source.extension()==".fbx"){
            ++models;
            auto file=stage/fs::relative(source,root/"ExternalModels");
            Surfaces surfaces;
            auto lib=read(file,&surfaces);
            if(lib.empty()&&surfaces.empty())continue;
            Cache cache;
            if(installed)cache.add(source);
            ++maps;bindings+=lib.size();
            auto rig=ReadExternalRig(source);std::set<std::string> hits;
            for(auto& p:rig.parts){
                auto u=p.texture.stem().u8string();
                auto key=lower(p.meshName+"/"+std::string(u.begin(),u.end()));
                if(surfaces.contains(key)){
                    auto& s=surfaces.at(key);
                    auto r=route(&s,false,CutoutHint(p.meshName,""));
                    clips+=r.cutout(false);blends+=r.blend;solids+=r.opaqueFabric();
                    muted+=!s.outline;++seenSurfaces;
                    assert(int(r.cutout(false))+int(r.blend)+int(r.opaqueFabric())==1);
                    if(!s.outline)assert(r.muteShell(r.clip,nullptr,true,true));
                    if(installed){
                        const auto* fromFile=cache.surface(p,key);
                        assert(fromFile&&fromFile->mode==s.mode&&fromFile->outline==s.outline);
                    }
                }
                if(!lib.contains(key))continue;
                hits.insert(key);
                auto& m=lib.at(key);
                if(installed){
                    auto* material=cache.find(p,key);
                    assert(material&&material->width==m.width&&material->color==m.color&&material->line==m.line);
                    ++cacheHits;
                }
                const bool hair=key.find("hair")<key.find('/');
                Options o;o.hair=hair;o.fabric=!hair;o.source=&m;o.mask=m.line;
                std::vector<Color> c(p.vertices.size(),{0,9,12,144});
                auto vertices=p.vertices,normals=p.normals;
                auto a=fit(p,o,c);
                assert(vertices==p.vertices&&normals==p.normals&&(!m.line||!a.width||m.width==0||!m.color[3]));
                for(auto v:c)assert(v[3]==144&&(v[1]&15)==9);
            }
            std::cout<<f.path().stem().string()<<" "<<hits.size()<<"/"<<lib.size()<<"\n";
            for(auto& [key,m]:lib)
                if(!hits.contains(key))++unmatched[key.substr(0,key.find('/'))];
            matched+=hits.size();assert(lib.empty()||!hits.empty());
        }
    }
    for(auto& [key,count]:unmatched)std::cout<<"unmatched "<<key<<" "<<count<<"\n";
    std::cout<<"surfaces="<<seenSurfaces<<" clip="<<clips<<" blend="<<blends<<" opaque="<<solids<<" noOutline="<<muted<<"\n";
    std::cout<<"cards="<<models<<" maps="<<maps<<" matched="<<matched<<"/"<<bindings
             <<" pmx="<<pmxCards<<" off="<<disabled<<" cacheHits="<<cacheHits<<"\n";
}
