// Link against the Loader-compatible imgui objects. No game process is needed.
#include "NativeApi.hpp"
#include "FaceTuningPanel.hpp"
#include <cassert>
#include <iostream>
#undef assert
#define assert(expr) do{if(!(expr)){std::cerr<<"check failed on line "<<__LINE__<<": "<<#expr<<"\n";std::exit(1);}}while(false)
using namespace GakuActors;
namespace GakuActors {
struct NativeApiTestAccess {
    static inline unsigned writes{},applies{};
    static inline int dummy;
    struct Buffer {void* header[4];FaceTuning::Texel values[4];};
    static void run(){
        using namespace FaceTuning;
        NativeApi api;
        Buffer buffer{};
        api.handleTarget_=[](void* h){return h;};
        api.arrayLength_=[](void*)->uintptr_t{return 4;};
        api.objectClass_=[](void* o){return o;};
        api.isValue_=[](void*){return false;};
        api.parent_=[](void*)->void*{return nullptr;};
        api.methods_=[](void*,void** iter)->const void*{
            auto index=reinterpret_cast<uintptr_t>(*iter);
            *iter=reinterpret_cast<void*>(index+1);
            return index<2?*iter:nullptr;
        };
        api.methodCount_=[](const void* m)->uint32_t{return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(m));};
        api.methodName_=[](const void* m){return reinterpret_cast<uintptr_t>(m)==1?"SetPixels32":"Apply";};
        api.methodFlags_=[](const void*,uint32_t*)->uint32_t{return 0;};
        api.invoke_=[](const void* method,void* obj,void** args,void**)->void*{
            assert(obj==&dummy);
            if(reinterpret_cast<uintptr_t>(method)==1){assert(args[0]);++writes;}
            else {assert(*static_cast<bool*>(args[0])&&!*static_cast<bool*>(args[1]));++applies;}
            return nullptr;
        };
        auto& driver=api.externalDrivers_[-1];
        auto& face=driver.tuning;
        face.target={-7,-1,5};
        face.initial=face.current={128,1};
        face.maps.push_back({&dummy,&buffer,{0,1,127,255}});
        driver.report={{"externalId","actor_a"},{"sourceFaceShade",{{"base",128}}}};
        auto& other=api.externalDrivers_[-2];
        other.tuning.target={-7,-2,6};
        other.tuning.initial=other.tuning.current={160,.5f};
        other.tuning.maps.push_back({nullptr,nullptr,{1}});
        other.report={{"externalId","actor_b"}};
        Channel channel;
        auto tick=[&]{api.UpdateFaceTuning(channel,{},-7);};
        channel.submit({{-7,-1,4},{205,0},false,1});
        tick();
        assert(!channel.read().message.empty()&&writes==0);
        channel.submit({face.target,{188,1},false,2});
        tick();
        assert(writes==1&&applies==1&&face.current.base==188&&other.tuning.current.base==160);
        assert(buffer.values[0]==SkinLight::definition(0,128));
        assert(buffer.values[3]==SkinLight::definition(188,128));
        assert(driver.report["sourceFaceShade"]["base"]==188);
        channel.submit({face.target,{188,0},false,3});
        tick();
        assert(buffer.values[0]==buffer.values[3]&&applies==2);
        channel.submit({face.target,face.initial,false,4});
        tick();
        assert(face.current==face.initial&&writes==3);
        channel.submit({face.target,face.initial,false,5});
        tick();
        assert(writes==3);
        channel.submit({face.target,{205,1},false,6});
        api.UpdateFaceTuning(channel,{},-8);
        assert(writes==3&&channel.read().rows.empty());
        tick();
        using Json=nlohmann::json;
        Json snapshot={{"actors",Json::array({{{"scene",-7},{"instance",-1}}})},{"busy",false}};
        auto request=Json::parse(R"({"action":"face_tune","scene":-7,"instance":-1,"generation":5,"base":160,"shade":0.5,"serial":41,"save":false})");
        auto invalid=request;
        invalid["generation"]=4u;
        assert(!desktop(channel,invalid,snapshot));
        invalid=request;invalid["shade"]=1.2;
        assert(!desktop(channel,invalid,snapshot));
        invalid=request;invalid["base"]=256;
        assert(!desktop(channel,invalid,snapshot));
        invalid=request;invalid["save"]="yes";
        assert(!desktop(channel,invalid,snapshot));
        snapshot["busy"]=true;
        assert(!desktop(channel,request,snapshot));
        snapshot["busy"]=false;
        assert(desktop(channel,request,snapshot));
        assert(snapshot["face_tuning"].size()==1&&snapshot["face_tuning"][0]["initial_base"]==128);
        tick();
        assert(writes==4&&face.current.base==160&&face.current.shade==.5f);
        assert(channel.read().completed==6&&channel.read().desktopCompleted==41);
        channel.submit({face.target,{188,1},false,7});
        tick();
        assert(desktop(channel,Json{{"action","snapshot"}},snapshot));
        assert(snapshot["face_ack"]==41&&snapshot["face_tuning"][0]["base"]==188);
        assert(other.tuning.current.base==160);
        std::cout<<"Desktop requests, validation, independent acknowledgements and live preview sync passed\n";
        std::cout<<"Private texture update, mask, reset, stale target, actor and scene isolation passed\n";
    }
};
}

static void checkPanel(){
    using namespace FaceTuning;
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.DisplaySize={640,490};io.IniFilename=nullptr;io.LogFilename=nullptr;
    unsigned char* pixels=nullptr;int w=0,h=0;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    Channel channel;
    Panel panel;
    Target actor{-2,-14,8};
    Row row{actor,"Actor 1",{128,1},{128,1}};
    channel.publish({row},{},{});
    auto draw=[&](float x,float y,bool down){
        io.MousePos=ImVec2(x,y);io.MouseDown[0]=down;
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({520,450});
        ImGui::Begin("Test",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize);
        ImGui::SetNextItemOpen(true,ImGuiCond_Always);
        panel.draw(channel);
        ImGui::End();ImGui::Render();
        assert(ImGui::GetDrawData()->TotalVtxCount>0);
    };
    draw(20,20,false);
    auto click=[&](float x,float y){
        draw(x,y,false);draw(x,y,true);draw(x,y,false);
        std::vector<Edit> edits;
        assert(channel.take(edits)&&!edits.empty());
        auto edit=edits.back();
        assert(edit.target==actor);
        row.current=edit.values;
        channel.publish({row},edits,"");
        return edit;
    };
    auto& style=ImGui::GetStyle();
    auto width=[&](const char* text){return ImGui::CalcTextSize(text).x+style.FramePadding.x*2+style.ItemSpacing.x;};
    float step=ImGui::GetFrameHeightWithSpacing(),textStep=ImGui::GetTextLineHeightWithSpacing();
    float presetY=style.WindowPadding.y+2*step+textStep+6;
    float x=style.WindowPadding.x+4;
    for(const auto& p:presets){
        auto edit=click(x,presetY);
        assert(edit.values.base==p.base&&!edit.save);
        x+=width(p.label);
    }
    const float sliderY=presetY+step+textStep;
    auto adjusted=click(280,sliderY);
    assert(adjusted.values.base>100&&adjusted.values.base<180&&!adjusted.save);
    auto shade=click(260,sliderY+step+2*textStep);
    assert(shade.values.shade>.4f&&shade.values.shade<.6f);
    auto saveY=sliderY+2*step+3*textStep;
    auto saved=click(style.WindowPadding.x+width("恢复导入值")+5,saveY);
    assert(saved.save&&saved.values==shade.values);
    auto reset=click(style.WindowPadding.x+4,saveY);
    assert(!reset.save&&reset.values==row.initial);
    ImGui::DestroyContext();
    std::cout<<"ImGui preset clicks, both sliders, save and reset passed\n";
}
int main(){
    NativeApiTestAccess::run();
    checkPanel();
}
