#include "../../src/Outfit.hpp"
#include "../../src/NeckFit.hpp"
#include "../../src/HeadParts.hpp"
#include "../../src/ExternalPmx.hpp"
#include <nlohmann/json.hpp>
#include <iostream>
#include <set>
#include <cwctype>
#include <sstream>
#include <windows.h>
#include <process.h>
#include <io.h>
#include <fcntl.h>
#include "Preview.hpp"
using namespace GakuActors;
namespace fs=std::filesystem;
using Json=nlohmann::json;
static std::string utf(const fs::path& p){
    auto bytes=p.u8string();return {reinterpret_cast<const char*>(bytes.data()),bytes.size()};
}
// Match stage_cast.py only for the assembled FBX listed by this download job.
static void applyDownloadNames(const fs::path& source,Json& card){
    const auto media=source.parent_path();
    if(_wcsicmp(media.filename().c_str(),L"media"))return;
    const auto manifest=media.parent_path()/L"model.json";
    std::error_code ec;
    if(!fs::is_regular_file(manifest,ec)||fs::file_size(manifest,ec)>4*1024*1024)return;
    const auto job=Json::parse(std::ifstream(manifest,std::ios::binary),nullptr,false);
    if(!job.contains("row")||!job.contains("files"))return;
    const auto& row=job.at("row");
    const auto& files=job.at("files");
    for(auto field:{"game","name","dress"}){
        if(!row.contains(field)||!row.at(field).is_string())return;
        const auto& value=row.at(field).get_ref<const std::string&>();
        if(value.size()>512||value.find_first_not_of(" \t\r\n")==std::string::npos)return;
    }
    const auto game=card.at("game").get<std::string>();
    if(_stricmp(row.at("game").get<std::string>().c_str(),game.c_str()))return;
    const auto key="media/"+game+".fbx";
    if(_wcsicmp(source.filename().c_str(),fs::u8path(game+".fbx").c_str())||
       !files.contains(key)||files.at(key)!=fs::file_size(source,ec)||ec)return;
    card["name"]=row.at("name");
    card["costume"]=row.at("dress");
}
static std::string keyOf(const fs::path& source){
    uint64_t id=14695981039346656037ull;
    for(auto ch:source.native()){id^=uint64_t(std::towlower(ch));id*=1099511628211ull;}
    std::ostringstream ss;ss<<"rig_"<<std::hex<<id;return ss.str();
}
static void writeEntry(const fs::path& path,const Json& row){
    auto temp=path;temp+=L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    if(fs::exists(temp))throw std::runtime_error("Staging path occupied");
    {std::ofstream out(temp,std::ios::binary);out<<row.dump(2);out.close();if(!out)throw std::runtime_error("Index write failed");}
    if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH)){
        std::error_code ignored;fs::remove(temp,ignored);throw std::runtime_error("Index already exists or locked");
    }
}
static int run(int argc,wchar_t** argv){
    if(argc==3&&!_wcsicmp(argv[1],L"--outfit-index")){
        Json rows=Json::array();
        auto data=Json::parse(std::ifstream(fs::absolute(argv[2]).parent_path()/L"ExternalReference.json"));
        TargetRig target;
        for(auto& [k,v]:data.items())target[k].bind=v.get<RigMatrix>();
        for(auto& file:fs::directory_iterator(fs::path(argv[2])))try{
            auto card=file.path();
            auto id=utf(card.stem());
            if(card.extension()!=L".json"||id.empty()||id.size()>64||
               id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=id.npos||
               !file.is_regular_file()||file.file_size()>65536)continue;
            auto row=Json::parse(std::ifstream(card));
            auto source=fs::u8path(row.at("source").get<std::string>());
            if(!source.is_absolute()||source.native().starts_with(L"\\")||!fs::is_regular_file(source))continue;
            bool pmx=!_wcsicmp(source.extension().c_str(),L".pmx");
            if(!pmx&&_wcsicmp(source.extension().c_str(),L".fbx"))continue;
            int mask=0,headSlots=0;
            if(!pmx){
                auto rig=ReadExternalRig(source);
                Wearables::prepareFace(rig,source,false);
                headSlots=HeadParts::available(rig);
                auto slots=Outfit::sections(rig);
                for(int slot:slots)if(slot!=Outfit::Body)mask|=slot;
                if(std::find(slots.begin(),slots.end(),Outfit::Body)!=slots.end())try{
                    auto plan=FitExternalRig(rig,target);
                    if(Outfit::complete(rig,plan,slots))mask|=Outfit::Body;
                }catch(const std::exception&){}
            }
            rows.push_back({{"id",id},{"name",row.value("name",id)},{"game",row.value("game","FBX")},
                {"costume",row.value("costume","")},{"outfit",row.value("outfit",Json::object())},{"mask",mask},{"canFace",bool(headSlots&HeadParts::Face)},{"canHair",bool(headSlots&HeadParts::Hair)}});
        }catch(const std::exception&){}
        std::cout<<rows.dump()<<std::endl;
        return 0;
    }
    const bool previewWear=argc==5&&!_wcsicmp(argv[1],L"--preview-wear");
    if(previewWear||((argc==3||argc==4)&&!_wcsicmp(argv[1],L"--wearables"))){
        fs::path card(argv[2]);
        if(fs::file_size(card)>65536)throw std::runtime_error("Invalid card");
        auto source=fs::u8path(Json::parse(std::ifstream(card)).at("source").get<std::string>());
        const int selection=previewWear?std::stoi(argv[4]):0;
        const bool whole=previewWear&&selection==32;
        const bool pmx=whole&&!_wcsicmp(source.extension().c_str(),L".pmx");
        if(!source.is_absolute()||source.native().starts_with(L"\\\\")||(!pmx&&_wcsicmp(source.extension().c_str(),L".fbx")))
            throw std::runtime_error("Local FBX required");
        pmx_model::DisplayRest display;
        auto rig=pmx?pmx_model::read(source,nullptr,nullptr,&display):ReadExternalRig(source);
        if(!pmx)Wearables::prepareFace(rig,source,whole);
        if(previewWear){
            auto data=Json::parse(std::ifstream(fs::path(argv[3])));
            TargetRig target;
            for(auto& [k,v]:data.items())target[k].bind=v.get<RigMatrix>();
            auto slots=Outfit::sections(rig);
            auto folder=fs::path(argv[3]).parent_path();
            auto choice=whole?NeckFit::Data{}:NeckFit::read(folder/"head-choice.json");
            HeadParts::Accessories cards{};
            if(choice.contains("accessory_cards"))cards=choice.at("accessory_cards").get<HeadParts::Accessories>();
            auto base=card.stem().string();
            int primary=HeadParts::baseMask(selection,base,cards);
            auto plan=pmx?pmx_model::fit(rig,target):FitExternalRig(rig,target);
            display.restore(rig);
            std::vector<int> roles;
            if(!whole){
                if(selection&Outfit::Body)roles=Outfit::retain(rig,plan,primary&31,slots);
                else HeadParts::retainBase(rig,plan,primary,slots);
            }
            NeckFit::Result seam,headSeam;
            if(!whole&&(selection&Outfit::Body)){
                Outfit::supportPanels(rig,plan,target);
                auto folder=fs::path(argv[3]).parent_path();
                auto data=NeckFit::read(folder/"neck.json");
                if(!(selection&HeadParts::Face)&&data.is_object()&&data.contains("ring")){
                    auto ring=NeckFit::profile(data.at("ring"),NeckFit::pivot(target.at("Head").bind),data.value("scale",1.f));
                    seam=NeckFit::join(rig,plan,target,ring);
                    auto report=seam.report();
                    for(auto& point:seam.fitted)report["rim"].push_back(point.pos);
                    std::ofstream(folder/"neck-result.json")<<report.dump();
                }
            }
            if(!whole&&(selection&HeadParts::Slots)){
                auto folder=fs::path(argv[3]).parent_path();
                auto choice=NeckFit::read(folder/"head-choice.json");
                auto center=NeckFit::pivot(target.at("Head").bind);
                auto scale=choice.at("scale").get<float>();
                if(!(scale>=.75f&&scale<=1.3f))throw std::runtime_error("Invalid head scale");
                auto ring=NeckFit::profile(NeckFit::read(folder/"neck.json").at("ring"),center);
                size_t first=rig.parts.size();
                headSeam=HeadParts::append(rig,plan,target,card.parent_path(),choice.value("face",""),
                                              choice.value("hair",""),selection,ring,(selection&Outfit::Body)?&seam:nullptr);
                if((selection&HeadParts::Face)&&(selection&Outfit::Body))
                    std::ofstream(folder/"neck-result.json")<<seam.report().dump();
                if(roles.empty())roles.resize(first,1);
                roles.resize(rig.parts.size(),Outfit::Body);
                if(scale!=1)for(size_t i=0;i<rig.parts.size();i++){
                    auto& p=rig.parts[i];
                    if(i<first&&roles[i]==Outfit::Body){
                        if(!(selection&HeadParts::Face))continue;
                        for(size_t j=0;j<p.vertices.size();j++){
                            auto& w=p.skin[j];float head=0;
                            for(int k=0;k<4;k++)if(w.weight[k]>0&&plan.targets.at(w.index[k])=="Head")head+=w.weight[k];
                            auto& x=p.vertices[j];x=NeckFit::add(x,NeckFit::mul(NeckFit::sub(x,center),head*(scale-1)));
                        }
                    }else for(auto& x:p.vertices)x=NeckFit::add(center,NeckFit::mul(NeckFit::sub(x,center),scale));
                }
                std::ofstream(folder/"head-result.json")<<headSeam.report().dump();
            }
            auto attached=rig.parts.size();
            if(!whole){
                HeadParts::appendAccessories(rig,plan,target,card.parent_path(),base,selection,cards);
                if(!roles.empty())roles.resize(rig.parts.size(),1);
                auto scale=choice.is_object()?choice.value("scale",1.f):1.f;
                if(!(scale>=.75f&&scale<=1.3f))throw std::runtime_error("Invalid accessory scale");
                if(scale!=1){
                    auto center=NeckFit::pivot(target.at("Head").bind);
                    for(size_t i=(selection&HeadParts::Slots)?attached:0;i<rig.parts.size();++i)
                        if(roles.empty()||roles[i]!=Outfit::Body)
                            for(auto& x:rig.parts[i].vertices)x=NeckFit::add(center,NeckFit::mul(NeckFit::sub(x,center),scale));
                }
            }
            std::ofstream weights;
            if(choice.is_object()&&choice.value("dynamicScale",false)){
                weights.open(folder/"wear.weights",std::ios::binary);
                weights.exceptions(std::ios::failbit|std::ios::badbit);
            }
            if(_isatty(_fileno(stdout))||_setmode(_fileno(stdout),_O_BINARY)<0)return 1;
            // Prefix of the optional viewer stream. Reserve texture IDs below 1000.
            std::map<fs::path,uint32_t> ids;
            size_t remaining=160*1024*1024;
            for(auto& p:rig.parts){
                auto [it,fresh]=ids.emplace(p.texture,uint32_t(ids.size()+1));
                auto header=[&](uint32_t code,uint32_t a,uint32_t b){
                    uint32_t h[]={code,it->second,a,b};
                    std::cout.write(reinterpret_cast<char*>(h),sizeof h);
                };
                if(fresh){
                    PreviewTexture t;
                    if(!ReadExternalTexture(p.texture,t,remaining)||t.pixels.empty())return 1;
                    remaining-=t.pixels.size()*sizeof(UINT);
                    if(headSeam.texture==p.texture)NeckFit::tint(headSeam,reinterpret_cast<unsigned char*>(t.pixels.data()),t.w,t.h,true);
                    if(seam.texture==p.texture)NeckFit::tint(seam,reinterpret_cast<unsigned char*>(t.pixels.data()),t.w,t.h,true);
                    int w=std::min(1024,t.w),h=std::min(1024,t.h);
                    header(1,w,h);
                    std::vector<UINT> line(w);
                    for(int y=0;y<h;y++){
                        for(int x=0;x<w;x++)line[x]=t.pixels[(y*t.h/h)*t.w+x*t.w/w];
                        std::cout.write(reinterpret_cast<char*>(line.data()),w*sizeof(UINT));
                    }
                }
                bool accessory=!whole&&(roles.empty()||roles.at(&p-rig.parts.data())!=Outfit::Body);
                header(2,uint32_t(p.vertices.size()),accessory?1:0);
                for(size_t i=0;i<p.vertices.size();i++){
                    if(weights.is_open()){
                        float weight=accessory?1.f:0.f;
                        if(!accessory&&i<p.skin.size()){
                            auto& w=p.skin[i];
                            for(int j=0;j<4;j++)if(w.weight[j]>0&&plan.targets.at(w.index[j])=="Head")weight+=w.weight[j];
                        }
                        weights.write(reinterpret_cast<const char*>(&weight),sizeof weight);
                    }
                    std::cout.write(reinterpret_cast<const char*>(&p.vertices[i]),12);
                    std::cout.write(reinterpret_cast<const char*>(&p.normals.at(i)),12);
                    std::cout.write(reinterpret_cast<const char*>(&p.uv.at(i)),8);
                }
            }
            return std::cout.flush()?0:1;
        }
        const int available=Wearables::available(rig);
        std::cout<<available<<std::endl;
        // Preview failures must not disable wearing or change the source model.
        if(argc==4&&available)try{
            fs::path dir(argv[3]);
            if(!fs::is_directory(dir)||!fs::is_empty(dir))return 0;
            const auto ref=fs::absolute(argv[0]).parent_path()/L"ExternalReference.json";
            auto data=Json::parse(std::ifstream(ref));TargetRig target;
            for(auto& [k,v]:data.items())target[k].bind=v.get<RigMatrix>();
            std::vector<int> slots;
            PreviewTextures textures;
            size_t remaining=160*1024*1024;
            for(auto& part:rig.parts){
                slots.push_back(Wearables::classify(rig,part));
                if(textures.contains(part.texture))continue;
                PreviewTexture t;
                if(!ReadExternalTexture(part.texture,t,remaining)||t.pixels.empty())return 0;
                remaining-=t.pixels.size()*sizeof(UINT);
                textures.emplace(part.texture,std::move(t));
            }
            FitExternalRig(rig,target);
            if(slots.size()!=rig.parts.size())return 0;
            // Keep the camera fixed even when removing the tallest headpiece.
            for(int pick=0;pick<=available;++pick)if((pick&available)==pick){
                if(!RenderExternalCard(rig,textures,dir/(std::to_string(pick)+".png"),true,1,&slots,pick))break;
            }
        }catch(const std::exception&){return 0;}
        return 0;
    }
    const std::wstring mode=argc>1?argv[1]:L"";
    bool pmx=mode==L"--pmx-library"||mode==L"--pmx-check"||mode==L"--pmx-audit";
    const auto ext=pmx?L".pmx":L".fbx";
    bool audit=mode==L"--audit"||mode==L"--pmx-audit";
    if(argc<4||!audit&&!pmx&&(std::wstring(argv[1])!=L"--library"&&std::wstring(argv[1])!=L"--check")){
        std::cerr<<"GakuActors.Convert.exe --audit|--check|--library|--pmx-audit|--pmx-check|--pmx-library INDEX_DIR INPUT_OR_FOLDER ...\n";return 2;
    }
    bool dry=audit||std::wstring(argv[1])==L"--check"||std::wstring(argv[1])==L"--pmx-check";
    fs::path library=fs::absolute(argv[2]);
    auto ref=fs::absolute(argv[0]).parent_path()/L"ExternalReference.json";
    auto data=Json::parse(std::ifstream(ref));TargetRig target;
    for(auto& [k,v]:data.items())target[k].bind=v.get<RigMatrix>();
    std::map<fs::path,std::string> registered;
    if(fs::exists(library))for(auto& e:fs::directory_iterator(library)){
        if(e.path().extension()!=L".json"||!e.is_regular_file()||e.file_size()>65536)continue;
        auto row=Json::parse(std::ifstream(e.path()),nullptr,false);
        if(!row.is_object()||!row.contains("source")||!row["source"].is_string())continue;
        auto file=fs::u8path(row["source"].get<std::string>());
        if(file.is_absolute()&&!file.native().starts_with(L"\\\\")&&fs::is_regular_file(file))
            registered[fs::canonical(file)]=utf(e.path().stem());
    }
    std::set<fs::path> inputs;
    for(int i=3;i<argc;i++){
        auto p=fs::absolute(argv[i]);
        if(p.native().starts_with(L"\\\\"))throw std::runtime_error("Only local paths are supported");
        if(fs::is_directory(p)){
            for(auto& e:fs::recursive_directory_iterator(p,fs::directory_options::skip_permission_denied))
                if(e.is_regular_file()&&!_wcsicmp(e.path().extension().c_str(),ext))inputs.insert(e.path());
        }else inputs.insert(p);
    }
    std::set<fs::path> jobs;
    if(!dry&&!pmx){
        auto detect=[&](fs::path dir){
            if(dir.filename()==L"media")dir=dir.parent_path();
            std::error_code ec;
            auto manifest=dir/L"model.json";
            if(!fs::is_regular_file(manifest,ec)||fs::file_size(manifest,ec)>4*1024*1024)return false;
            auto m=Json::parse(std::ifstream(manifest),nullptr,false);
            if(!m.is_object()||!m.contains("row")||!m["row"].is_object()||!m["row"]["game"].is_string())return false;
            auto game=m["row"].value("game","");
            for(auto& c:game)c=char(std::toupper((unsigned char)c));
            if(game!="SCSP"&&game!="UMA"&&game!="CGSS"&&game!="MLTD")return false;
            if(!fs::is_directory(dir/L"source")&&!fs::exists(dir/L"parts.json"))return false;
            jobs.insert(fs::canonical(dir));return true;
        };
        for(int i=3;i<argc;i++)if(fs::is_directory(argv[i]))detect(fs::canonical(argv[i]));
        for(auto& p:inputs){
            // A stale selection is an error for that row, not for every
            // neighbouring job. Leave it for the normal per-input report.
            std::error_code ec;
            auto dir=fs::canonical(p,ec).parent_path();
            if(ec)continue;
            for(int depth=0;depth<5&&!dir.empty();++depth,dir=dir.parent_path())
                if(detect(dir))break;
        }
        std::erase_if(inputs,[&](const auto& path){
            std::error_code ec;
            auto dir=fs::canonical(path,ec).parent_path();
            if(ec)return false;
            while(dir!=dir.root_path()){
                if(jobs.contains(dir))return true;
                dir=dir.parent_path();
            }
            return false;
        });
    }
    if(inputs.empty()&&jobs.empty())throw std::runtime_error(pmx?"未找到 PMX 文件":"未找到 FBX 文件");
    int errors=0;
    size_t current=0;
    wchar_t flag[2]{};
    bool report=!dry&&GetEnvironmentVariableW(L"GAKUACTORS_IMPORT_PROGRESS",flag,2)==1&&flag[0]==L'1';
    auto progress=[&](int step,const char* label){
        if(report)std::cout<<Json{{"progress",label},{"step",step},{"index",current},
                                  {"total",jobs.size()+inputs.size()}}.dump()<<std::endl;
    };
    for(auto& job:jobs){
        ++current;
        progress(0,"检查模型清单和已有角色卡");
        auto root=ref.parent_path();
        auto py=root/L"runtime/python.exe";
        if(!fs::is_regular_file(py))py=root/L"ResourceBackend/.venv/Scripts/python.exe";
        auto script=root/L"Import/tools/ExternalModel/import_job.py";
        // Use the installed interpreter and worker only. Never load code from the model.
        auto quote=[](const fs::path& p){return L"\""+p.wstring()+L"\"";};
        std::cout.flush();
        auto status=_wspawnl(_P_WAIT,py.c_str(),quote(py).c_str(),L"-I",L"-B",L"-X",L"utf8",
            quote(script).c_str(),quote(library).c_str(),quote(job).c_str(),(const wchar_t*)nullptr);
        if(status!=0){
            ++errors;
            if(status!=3)std::cout<<Json{{"source",utf(job)},{"error","源模型转换组件缺失或异常退出"}}.dump()<<std::endl;
        }
    }
    for(auto path:inputs){
        ++current;
        progress(0,"读取模型文件");
        try{
            if(_wcsicmp(path.extension().c_str(),ext)||!fs::is_regular_file(path))throw std::runtime_error(pmx?"需要本地 PMX 文件":"需要本地 FBX 文件");
            auto p=fs::canonical(path);if(p.native().starts_with(L"\\\\"))throw std::runtime_error("Unsupported path");
            std::string title;
            pmx_model::DisplayRest display;
            auto rig=pmx?pmx_model::read(p,&title,nullptr,!dry&&!registered.contains(p)?&display:nullptr):ReadExternalRig(p);
            if(!pmx)Wearables::prepareFace(rig,p,true);
            // Decoding is required even for audits and models with supplied
            // thumbnails. File size and extension alone can pass a broken image.
            bool found=registered.contains(p);
            std::set<fs::path> checked;
            // Keep decoded pixels only during this model's first import.
            // Materials, portraits and attachment variants often share atlases.
            PreviewTextures textures;
            size_t remaining=dry||found?0:160*1024*1024;
            for(const auto& part:rig.parts)if(!part.texture.empty()&&checked.insert(part.texture).second){
                PreviewTexture image;
                if(!ReadExternalTexture(part.texture,image,remaining))
                    throw std::runtime_error("贴图无法读取，请检查 PNG/JPG 格式和 8192 像素上限："+utf(part.texture.filename()));
                size_t bytes=image.pixels.size()*sizeof(UINT);
                if(bytes){
                    remaining-=bytes;
                    textures.emplace(part.texture,std::move(image));
                }
            }
            progress(35,"适配骨骼与蒙皮");
            auto info=pmx?pmx_model::fit(rig,target):FitExternalRig(rig,target);
            display.restore(rig);
            progress(70,"检查角色卡与预览图");
            auto id=keyOf(p);
            if(found)id=registered.at(p);
            if(pmx&&!dry&&!found){
                int slots=0;
                for(auto& part:rig.parts){
                    using Slot=GakuActors::ExternalPart::Attachment;
                    if(part.attachment==Slot::Wings)slots|=1;
                    if(part.attachment==Slot::Stand)slots|=2;
                }
                if(slots){
                    auto dir=library/L"Previews";fs::create_directories(dir);
                    for(int mask=0;mask<4;mask++)if((mask&slots)==mask){
                        auto card=dir/(id+"_parts"+std::to_string(mask)+".png");
                        if(!RenderExternalCard(rig,textures,card,false,mask))throw std::runtime_error("附件预览生成失败");
                    }
                }
            }
            auto picture=[&](std::wstring suffix){
                auto leaf=p.stem().wstring()+suffix+L".png";
                for(auto dir:{p.parent_path(),p.parent_path().parent_path()})if(fs::is_regular_file(dir/leaf))return utf(dir/leaf);
                if(!found&&!dry){
                    auto dir=library/L"Previews";fs::create_directories(dir);
                    auto file=dir/(fs::u8path(id).wstring()+suffix+L".png");
                    if(!fs::exists(file)&&RenderExternalCard(rig,textures,file,suffix==L"_portrait"))return utf(file);
                    if(fs::is_regular_file(file))return utf(file);
                }
                return std::string{};
            };
            Json row={{"source",utf(p)},{"name",title.empty()?utf(p.stem()):title},{"game",rig.profile},{"costume",utf(p.parent_path().filename())},
                {"portrait",picture(L"_portrait")},{"full",picture(L"_full")},{"conversion",1},
                {"meshCount",rig.parts.size()},{"morphCount",info.morphs},{"bindCount",info.bones.size()},
                {"fallbackClusters",info.fallback},{"dynamicClusters",info.dynamic},{"axes",{rig.x,1,rig.z}}};
            if(!pmx)applyDownloadNames(p,row);
            if(!dry&&!found){
                progress(95,"保存角色卡");
                fs::create_directories(library);writeEntry(library/(id+".json"),row);registered[p]=id;
            }
            row["id"]=id;row["result"]=found?"existing":dry?"checked":"indexed";
            if(audit){
                // The legacy totals include unweighted helpers. Count only
                // influences still present after resolving PMX parent chains.
                if(pmx){
                    size_t clusters=0,corners=0;
                    for(const auto& b:info.bindings)if(b.method=="fallback"){
                        ++clusters;corners+=b.corners;
                    }
                    row["weightedFallbackClusters"]=clusters;
                    row["fallbackCornerInfluences"]=corners;
                    row["parentInfluences"]=rig.parentInfluences;
                }
                row["fingerRails"]=info.fingerRails;
                row["drivers"]=info.weightedTargets;
                row["bindings"]=Json::array();
                for(auto& b:info.bindings)row["bindings"].push_back({
                    {"source",b.source},{"parent",b.parent},{"target",b.target},
                    {"method",b.method},{"corners",b.corners}});
            }
            std::cout<<row.dump()<<std::endl;
        }catch(const std::exception& e){
            std::cout<<Json{{"source",utf(path)},{"error",e.what()}}.dump(-1,' ',false,Json::error_handler_t::replace)<<std::endl;errors++;
        }
    }
    return errors?1:0;
}
int wmain(int argc,wchar_t** argv){
    try{return run(argc,argv);}catch(const std::exception& e){
        std::cout<<Json{{"error",e.what()}}.dump(-1,' ',false,Json::error_handler_t::replace)<<std::endl;return 2;
    }
}
