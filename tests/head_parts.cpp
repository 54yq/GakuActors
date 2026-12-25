#include "../src/HeadParts.hpp"
#include "../src/ExternalLiveFace.hpp"
#include "../src/ExternalStrands.hpp"
#include <cassert>
#include <iostream>
using namespace GakuActors;

// target.json, native face contour, isolated External folder, FBX card IDs
int wmain(int argc,wchar_t** argv){
    if(argc<6)return 2;
    TargetRig target;
    auto data=NeckFit::read(argv[1]);
    for(auto& [name,row]:data.items())target[name].bind=row.get<RigMatrix>();
    auto opening=NeckFit::profile(NeckFit::read(argv[2]),NeckFit::pivot(target.at("Head").bind));
    assert(!opening.empty());
    std::filesystem::path folder=argv[3];
    std::vector<std::string> cards{""};
    for(int i=4;i<argc;i++)cards.push_back(std::filesystem::path(argv[i]).string());
    assert(!HeadParts::hide(64,false,true,false)&&!HeadParts::hide(128,true,false,false));
    assert(!HeadParts::hide(192,true,true,true)&&!HeadParts::hide(64,true,true,false));
    assert(HeadParts::hide(64,true,false,false)&&HeadParts::hide(128,false,true,false));
    int samples=0;
    for(auto& body:cards)for(auto& face:cards)for(auto& hair:cards){
        int mask=(body.empty()?0:16)|(face.empty()?0:64)|(hair.empty()?0:128);
        if(!mask){++samples;continue;}
        auto id=body.empty()?(face.empty()?hair:face):body;
        auto rig=ReadExternalRig(HeadParts::source(folder,id));
        auto roles=Outfit::sections(rig);
        auto plan=FitExternalRig(rig,target);
        NeckFit::Result bodySeam;
        if(mask&16){
            Outfit::retain(rig,plan,16,roles);
            Outfit::supportPanels(rig,plan,target);
            if(!(mask&64))bodySeam=NeckFit::join(rig,plan,target,opening);
        }else HeadParts::retainBase(rig,plan,mask,roles);
        auto before=rig.parts.size();
        auto panels=plan.panels;
        auto seam=HeadParts::append(rig,plan,target,folder,face,hair,mask,opening,(mask&16)?&bodySeam:nullptr);
        if(mask&16)assert(bodySeam.applied()||bodySeam.status=="intact");
        if(!body.empty()&&face==body)assert(seam.status=="intact"&&bodySeam.status=="intact");
        assert(panels==plan.panels);
        if(mask&64){
            assert(seam.status=="intact"||(seam.applied()&&seam.samples==7&&seam.after<.00005f));
            RefineLiveFace(rig);
        }
        size_t vertices=0,faces=0,hairs=0,hairBones=0;
        for(size_t k=0;k<rig.parts.size();k++){
            auto& p=rig.parts[k];vertices+=p.vertices.size();
            assert(p.vertices.size()==p.skin.size()&&p.vertices.size()==p.uv.size());
            for(auto& m:p.morphs)assert(m.delta.size()==p.vertices.size());
            if(k<before)continue;
            int slot=HeadParts::role(p);
            assert(slot&mask);
            if(slot==64)faces++;
            if(slot==128)hairs++;
            for(auto& w:p.skin){
                float sum=0;
                for(int j=0;j<4;j++)if(w.weight[j]>0){
                    sum+=w.weight[j];
                    auto& name=plan.targets.at(w.index[j]);
                    assert(target.at(name).bind==plan.bones.at(w.index[j]).bind);
                    if(slot==128&&name.find("Hair")!=name.npos)hairBones++;
                }
                assert(std::abs(sum-1)<.0001f);
            }
        }
        assert(bool(faces)==!face.empty()&&bool(hairs)==!hair.empty());
        assert(vertices==plan.vertices);
        if(hairs){
            auto donor=ReadExternalRig(HeadParts::source(folder,hair));
            assert(hairs==std::count_if(donor.parts.begin(),donor.parts.end(),[](auto& p){return HeadParts::role(p)==128;}));
            assert(hairBones>0);
            ExternalStrands strands;strands.prepare(rig,plan);
        }
        ++samples;
        std::cout<<samples<<" "<<mask<<" "<<faces<<" "<<hairs<<" "<<hairBones<<std::endl;
    }
    std::cout<<samples<<" combinations passed\n";
}
