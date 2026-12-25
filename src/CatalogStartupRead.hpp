#pragma once
#include <cstdint>
#include <string_view>

namespace GakuActors {
// Scheduling only: never calls Unity or enables resource/model mutations.
class CatalogStartupRead {
    bool attempted_{},settled_{};
    uint64_t settledSince_{};
    uint64_t retryAt_{};
    unsigned delayMs_{1000};
public:
    static bool NotReady(std::string_view reason) {
        return reason.find("not found master db file")!=std::string_view::npos ||
            reason=="游戏运行时尚未就绪" || reason=="游戏人物或服装数据尚未就绪" ||
            reason=="游戏服装目录尚未就绪" || reason=="游戏人物目录尚未就绪";
    }
    bool Pending()const{return !attempted_;}
    bool Due(bool connectedOrAdmitted,bool busy,uint64_t now) {
        if(!Pending())return false;
        if(!connectedOrAdmitted||busy){settled_=false;return false;}
        if(!settled_){settled_=true;settledSince_=now;return false;}
        return now>=retryAt_&&now>=settledSince_&&now-settledSince_>=750;
    }
    void Begin(){attempted_=true;}
    void Retry(uint64_t now){
        attempted_=false;
        retryAt_=now+delayMs_;
        if(delayMs_<8000)delayMs_*=2;
    }
};
}
