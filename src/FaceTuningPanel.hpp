#pragma once
#include "ExternalFaceTuning.hpp"
#include <imgui.h>
#include <chrono>

namespace GakuActors::FaceTuning {
class Panel {
    using Clock=std::chrono::steady_clock;
    Clock::time_point refresh_{},nextEdit_{};
    View view_;
    Target selected_;
    Values draft_;
    uint64_t serial_{},pending_{};
    bool dirty_{};
public:
    void draw(Channel& channel){
        if(!ImGui::CollapsingHeader("面部受光 · SCSP"))return;
        const auto now=Clock::now();
        if(now>=refresh_||pending_){
            view_=channel.read();
            refresh_=now+std::chrono::milliseconds(150);
            if(pending_&&view_.completed>=pending_)pending_=0;
        }
        if(view_.rows.empty()){
            ImGui::TextWrapped("导入带有脸部遮罩的 SCSP 人物后，可在这里实时调节。");
            return;
        }
        auto choice=std::find_if(view_.rows.begin(),view_.rows.end(),[&](auto& row){return row.target==selected_;});
        auto select=[&](const Row& row){
            selected_=row.target;draft_=row.current;dirty_=false;pending_=0;
        };
        if(choice==view_.rows.end()){choice=view_.rows.begin();select(*choice);}
        if(!pending_&&!dirty_)draft_=choice->current;
        ImGui::PushID("scsp-face");
        ImGui::SetNextItemWidth(-1);
        if(ImGui::BeginCombo("##角色",choice->name.c_str())){
            for(auto i=view_.rows.begin();i!=view_.rows.end();++i){
                ImGui::PushID(i->target.instance);
                if(ImGui::Selectable(i->name.c_str(),i==choice)){choice=i;select(*i);}
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::PushID(selected_.instance);
        ImGui::TextDisabled("仅预览所选人物，保留舞台灯光与投影");
        bool instant=false;
        for(const auto& p:presets){
            if(&p!=presets&&ImGui::GetContentRegionAvail().x>0){
                const auto& style=ImGui::GetStyle();
                if(ImGui::GetItemRectMax().x+style.ItemSpacing.x+ImGui::CalcTextSize(p.label).x+2*style.FramePadding.x
                    <ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x)ImGui::SameLine();
            }
            if(ImGui::Button(p.label)){draft_.base=p.base;instant=true;}
        }
        ImGui::TextUnformatted("脸部明暗");
        ImGui::SetNextItemWidth(-1);
        dirty_|=ImGui::SliderInt("##明暗",&draft_.base,0,255,"%d",ImGuiSliderFlags_AlwaysClamp);
        instant|=ImGui::IsItemDeactivatedAfterEdit();
        if(ImGui::SmallButton("-1")){draft_.base=std::max(0,draft_.base-1);instant=true;}
        ImGui::SameLine();
        if(ImGui::SmallButton("+1")){draft_.base=std::min(255,draft_.base+1);instant=true;}
        ImGui::SameLine();ImGui::TextDisabled("值越大，阴影越浅");
        ImGui::TextUnformatted("脸部遮罩强度");
        ImGui::SetNextItemWidth(-1);
        float percent=draft_.shade*100.f;
        if(ImGui::SliderFloat("##遮罩",&percent,0.f,100.f,"%.0f%%",ImGuiSliderFlags_AlwaysClamp)){
            draft_.shade=percent*.01f;dirty_=true;
        }
        instant|=ImGui::IsItemDeactivatedAfterEdit();
        ImGui::TextWrapped("只调整贴图自带的暗部。鼻口红影明显时，先试柔和 188。");
        if(ImGui::Button("恢复导入值")){draft_=choice->initial;instant=true;}
        if(ImGui::GetContentRegionAvail().x>ImGui::CalcTextSize("恢复导入值保存为 SCSP 默认值").x+40)ImGui::SameLine();
        bool save=ImGui::Button("保存为 SCSP 默认值");
        ImGui::TextWrapped("保存两项参数，供以后导入使用。恢复导入值只撤销本次预览。");
        if(instant||save||(dirty_&&now>=nextEdit_)){
            pending_=++serial_;
            if(!channel.submit({selected_,draft_,save,pending_}))pending_=0;
            nextEdit_=now+std::chrono::milliseconds(50);
            dirty_=false;
        }
        if(!pending_&&view_.messageTarget==selected_&&!view_.message.empty())
            ImGui::TextWrapped("%s",view_.message.c_str());
        ImGui::PopID();
        ImGui::PopID();
    }
};
} // namespace GakuActors::FaceTuning
