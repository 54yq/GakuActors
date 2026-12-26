#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace GakuActors::TranslatorFit {
using Json=nlohmann::json;
inline constexpr auto filename="TranslatorFit.json";
inline const std::set<std::string> profiles{"CGSS","MLTD","SCSP","UMA","PMX"};

// Only fitting inputs may override a card. No paths, identifiers, rig
// selection, probes or arbitrary fields from the external model manifest.
struct Rule {
    enum Type { Toggle, Integer, Scalar } type;
    double low{},high{};
    Json initial=nullptr;
};
inline const std::map<std::string,Rule>& rules(){
    static const std::map<std::string,Rule> values=[]{
        std::map<std::string,Rule> m;
        for(auto key:{"nativeSkinLight","nativeFaceField","fitCentralLight","fitJawField",
                      "faceReceiveShadows","castShadows","twoSidedShadows","faceBackCull",
                      "joinNeckNormals","nativeThroatSlope","fitOpening","fitJawInk",
                      "fitPanelStrain","strandContact","fitCavity","anatomicalNormals","fitSourceOutline"})
            m[key]={Rule::Toggle};
        for(auto key:{"faceOutlineWidth","clothOutlineWidth","hairOutlineWidth","faceRimLevel","hairRimLevel"})
            m[key]={Rule::Integer,0,15};
        for(auto key:{"faceBaseRed","outlineWeight","faceOutline","hairGloss","hairResponse","hairBaseAlpha"})
            m[key]={Rule::Integer,0,255};
        m["cheekNormal"]={Rule::Integer,0,60};
        m["strandSmoothing"]=m["eyeFollow"]={Rule::Integer,0,100};
        m["neckResponse"]={Rule::Integer,-1,127};
        m["reflectionGain"]={Rule::Scalar,0,4};
        m["crownAspect"]={Rule::Scalar,.5,2};
        m["throatNormal"]={Rule::Scalar,0,1};
        m["lipTransitionMs"]={Rule::Scalar,0,200};
        m["lipLimitScale"]={Rule::Scalar,.5,1.5,1.0};
        m["centralNormalStrength"]={Rule::Scalar,0,1,1.0};
        m["jawNormalStrength"]={Rule::Scalar,0,1,.65};
        m["elbowNormalStrength"]=m["wristNormalStrength"]={Rule::Scalar,0,1,.38};
        m["jawDefStrength"]=m["neckDefStrength"]={Rule::Scalar,0,1,1.0};
        m["skinDefGreen"]={Rule::Integer,0,255};
        return m;
    }();
    return values;
}

inline Json initialConfig(){
    Json root={{"version",1},{"global",Json::object()},{"sources",Json::object()}};
    for(const auto& [key,rule]:rules())root["global"][key]=rule.initial;
    for(const auto& name:profiles)root["sources"][name]=Json::object();
    return root;
}

inline void validate(const Json& values,const std::string& location){
    if(!values.is_object())throw std::runtime_error(location+" must be an object");
    for(const auto& [key,value]:values.items()){
        auto it=rules().find(key);
        if(it==rules().end())throw std::runtime_error("unknown setting "+location+"."+key);
        if(value.is_null())continue; // inherit
        const auto& r=it->second;
        bool valid=r.type==Rule::Toggle?value.is_boolean():
            (r.type==Rule::Integer?value.is_number_integer():value.is_number())&&
            value.get<double>()>=r.low&&value.get<double>()<=r.high;
        if(!valid)throw std::runtime_error("invalid value for "+location+"."+key);
    }
}

inline Json parse(const std::string& bytes){
    using Event=Json::parse_event_t;
    std::vector<std::set<std::string>> keys;
    auto root=Json::parse(bytes,[&](int depth,Event event,Json& node){
        if(depth>4)throw std::runtime_error("excessive nesting");
        if(event==Event::object_start)keys.emplace_back();
        if(event==Event::object_end)keys.pop_back();
        if(event==Event::key&&!keys.back().insert(node.get<std::string>()).second)
            throw std::runtime_error("duplicate setting "+node.get<std::string>());
        return true;
    });
    if(!root.is_object()||!root.contains("version")||!root.at("version").is_number_integer()||
       root.at("version")!=1)throw std::runtime_error("expected version 1");
    for(auto& [key,value]:root.items()){
        if(key=="global")validate(value,key);
        else if(key=="sources"){
            if(!value.is_object())throw std::runtime_error("sources must be an object");
            for(auto& [name,settings]:value.items()){
                if(!profiles.contains(name))throw std::runtime_error("unknown source "+name);
                validate(settings,"sources."+name);
            }
        }else if(key!="version")throw std::runtime_error("unknown section "+key);
    }
    return root;
}

struct Snapshot {
    Json applied=Json::object();
    std::string status="defaults",error;
    size_t revision{};
    void merge(Json& card)const{
        for(const auto& [k,v]:applied.items())card[k]=v;
    }
    Json report()const{
        return {{"status",status},{"revision",revision},{"applied",applied},{"error",error}};
    }
};

// Owned by the Unity-thread NativeApi. Read at attach only. Keep a validated
// document across casts, never a merged card or references into a live actor.
class Reader {
    std::filesystem::path path_;
    Json last_;
    std::string bytes_;
    size_t revision_=0;
    static constexpr size_t limit=64*1024;
    static void seed(const std::filesystem::path& path){
#ifdef _WIN32
        auto text=initialConfig().dump(2)+"\n";
        HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE){
            if(GetLastError()==ERROR_FILE_EXISTS)return;
            throw std::runtime_error("cannot create TranslatorFit.json");
        }
        DWORD written=0;
        bool ok=WriteFile(file,text.data(),static_cast<DWORD>(text.size()),&written,nullptr)!=0;
        CloseHandle(file);
        if(!ok||written!=text.size())throw std::runtime_error("cannot write TranslatorFit.json");
#else
        (void)path;
#endif
    }
public:
    Snapshot read(const std::filesystem::path& directory,const std::string& profile){
        Snapshot result;
        if(!profiles.contains(profile))return result;
        auto path=directory/filename;
        bool first=path!=path_;
        if(first){path_=path;last_=nullptr;bytes_.clear();revision_=0;}
        try{
            if(first&&!std::filesystem::exists(path))seed(path);
            if(!std::filesystem::exists(path)){
                if(!last_.is_null()){last_=nullptr;bytes_.clear();++revision_;}
            }else{
                if(!std::filesystem::is_regular_file(path))throw std::runtime_error("expected a regular file");
                std::ifstream stream(path,std::ios::binary);
                if(!stream)throw std::runtime_error("cannot read TranslatorFit.json");
                std::string data(limit+1,'\0');
                stream.read(data.data(),data.size());
                if(stream.bad()||(!stream.eof()&&stream.fail()))throw std::runtime_error("incomplete read");
                data.resize(static_cast<size_t>(stream.gcount()));
                if(data.empty()||data.size()>limit||data.find('\0')!=std::string::npos)
                    throw std::runtime_error("expected 1 to 65536 UTF-8 bytes");
                if(data!=bytes_){
                    auto next=parse(data);
                    last_=std::move(next);
                    bytes_=std::move(data);
                    ++revision_;
                }
                result.status="loaded";
            }
        }catch(const std::exception& e){
            result.error=e.what();
            result.status=last_.is_null()?"defaults":"lastGood";
        }
        result.revision=revision_;
        auto overlay=[&](const Json& values){
            for(const auto& [k,v]:values.items())if(!v.is_null())result.applied[k]=v;
        };
        if(last_.contains("global"))overlay(last_.at("global"));
        if(last_.contains("sources")&&last_.at("sources").contains(profile))
            overlay(last_.at("sources").at(profile));
        return result;
    }
};
} // namespace GakuActors::TranslatorFit
