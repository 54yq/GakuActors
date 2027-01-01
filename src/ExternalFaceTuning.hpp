#pragma once
#include "TranslatorFit.hpp"
#include "ExternalScsp.hpp"
#include "ExternalSkinLight.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace GakuActors::FaceTuning {
struct Values {
    int base{128};
    float shade{1.f};
    bool operator==(const Values&)const=default;
    bool valid()const{return base>=0&&base<=255&&std::isfinite(shade)&&shade>=0&&shade<=1;}
};
struct Preset {const char* label;int base;};
inline constexpr Preset presets[]={{"深影 128",128},{"均衡 160",160},{"柔和 188",188},{"浅影 205",205}};

// Same linear coefficients and sRGB encoding as the original SCSP import.
// Only the private face control texture changes. Never touch the light or atlas.
using Texel=std::array<unsigned char,4>;
inline void render(Values v,const std::vector<unsigned char>& mask,Texel* pixels){
    if(!v.valid()||!pixels||mask.empty())throw std::invalid_argument("Invalid face control");
    Texel lut[256];
    for(int i=0;i<256;++i)lut[i]=SkinLight::definition(Scsp::shadowRed(v.base,static_cast<unsigned char>(i),v.shade),128);
    for(auto x:mask)*pixels++=lut[x];
}

struct Target {
    int scene{},instance{};
    uint64_t generation{};
    bool operator==(const Target&)const=default;
};
struct Row {
    Target target;
    std::string name;
    Values initial,current;
};
struct Edit {
    Target target;
    Values values;
    bool save{};
    uint64_t serial{};
    bool fromDesktop{};
};
struct View {
    std::vector<Row> rows;
    uint64_t completed{},desktopCompleted{};
    std::string message;
    Target messageTarget;
};

// The Loader panel and Unity tick may run on different threads. Only move
// plain values between them. Consecutive slider edits replace one another.
class Channel {
    std::mutex mutex_;
    std::atomic<bool> requested_{};
    View view_;
    std::vector<Edit> edits_;
public:
    View read(){
        std::lock_guard lock(mutex_);
        requested_=true;
        return view_;
    }
    bool submit(Edit e){
        std::lock_guard lock(mutex_);
        if(!edits_.empty()&&!edits_.back().save&&!e.save&&edits_.back().fromDesktop==e.fromDesktop&&edits_.back().target==e.target)edits_.back()=e;
        else if(edits_.size()<128)edits_.push_back(e);
        else return false;
        requested_=true;
        return true;
    }
    bool take(std::vector<Edit>& edits){
        if(!requested_.exchange(false))return false;
        std::lock_guard lock(mutex_);
        edits.swap(edits_);
        return true;
    }
    void publish(std::vector<Row> rows,const std::vector<Edit>& edits,std::string message){
        std::lock_guard lock(mutex_);
        view_.rows=std::move(rows);
        if(!edits.empty()){
            for(const auto& e:edits)(e.fromDesktop?view_.desktopCompleted:view_.completed)=e.serial;
            view_.messageTarget=edits.back().target;
            view_.message=std::move(message);
        }
    }
};

// Optional fields on the existing desktop snapshot. No Unity objects cross the pipe.
inline bool desktop(Channel& channel,const nlohmann::json& request,nlohmann::json& snapshot){
    using Json=nlohmann::json;
    auto view=channel.read();
    snapshot["face_ack"]=view.desktopCompleted;
    auto& rows=snapshot["face_tuning"]=Json::array();
    bool editing=request.at("action")=="face_tune";
    auto integer=[&](const char* key){return request.contains(key)&&request[key].is_number_integer();};
    for(const auto& row:view.rows){
        const auto t=row.target;
        const auto& actors=snapshot.at("actors");
        if(std::none_of(actors.begin(),actors.end(),[&](const auto& a){
            return a.at("instance")==t.instance&&a.at("scene")==t.scene;
        }))continue;
        rows.push_back({{"scene",t.scene},{"instance",t.instance},{"generation",t.generation},
            {"base",row.current.base},{"shade",row.current.shade},
            {"initial_base",row.initial.base},{"initial_shade",row.initial.shade},
            {"message",t==view.messageTarget?view.message:""}});
        if(!editing||snapshot.at("busy")==true||!integer("scene")||!integer("instance")||
           !integer("generation")||request["scene"]!=t.scene||request["instance"]!=t.instance||
           !request["generation"].is_number_unsigned()||request["generation"]!=t.generation)continue;
        if(!integer("base")||request["base"]<0||request["base"]>255||
           !request.contains("shade")||!request["shade"].is_number()||
           request["shade"]<0||request["shade"]>1||!request.contains("save")||!request["save"].is_boolean()||
           !integer("serial")||!request["serial"].is_number_unsigned()||request["serial"]==0)continue;
        Values values{request["base"].get<int>(),request["shade"].get<float>()};
        if(values.valid()&&channel.submit({t,values,request["save"].get<bool>(),request["serial"].get<uint64_t>(),true}))
            editing=false;
    }
    return !editing;
}

inline std::string updatedConfig(const std::string& original,Values v){
    if(!v.valid())throw std::invalid_argument("Invalid face settings");
    auto doc=TranslatorFit::parse(original);
    auto& source=doc["sources"]["SCSP"];
    source["faceBaseRed"]=v.base;
    source["jawDefStrength"]=v.shade;
    auto result=doc.dump(2)+"\n";
    if(result.size()>65536)throw std::runtime_error("TranslatorFit.json too large");
    TranslatorFit::parse(result);
    return result;
}
#ifdef _WIN32
// Save only on explicit user action. Re-read the latest settings so edits
// to unrelated sources are preserved. Never replace a malformed file.
inline void save(const std::filesystem::path& directory,Values values){
    const auto path=directory/TranslatorFit::filename;
    auto read=[&]{
        if(!std::filesystem::is_regular_file(path)||std::filesystem::file_size(path)>65536)
            throw std::runtime_error("Invalid TranslatorFit.json");
        std::ifstream input(path,std::ios::binary);
        std::string bytes(65537,'\0');
        input.read(bytes.data(),bytes.size());
        if(!input.eof()||input.bad()||!input.gcount())throw std::runtime_error("Cannot read TranslatorFit.json");
        bytes.resize(static_cast<size_t>(input.gcount()));
        return bytes;
    };
    const auto original=read();
    auto data=updatedConfig(original,values);
    if(data==original)return;
    auto tmp=path;
    tmp+=L".face-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L".tmp";
    HANDLE file=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot create face settings");
    DWORD n{};
    bool ok=WriteFile(file,data.data(),static_cast<DWORD>(data.size()),&n,nullptr)&&n==data.size()&&FlushFileBuffers(file);
    CloseHandle(file);
    try{
        if(!ok||read()!=original||!ReplaceFileW(path.c_str(),tmp.c_str(),nullptr,0,nullptr,nullptr))
            throw std::runtime_error("Cannot replace face settings");
    }catch(...){DeleteFileW(tmp.c_str());throw;}
}
#endif
} // namespace GakuActors::FaceTuning
