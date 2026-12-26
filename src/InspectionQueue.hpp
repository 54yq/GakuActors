#pragma once
#include "Catalog.hpp"
#include <atomic>
#include <chrono>
#include <deque>
#include <future>
#include <memory>
#include <mutex>

namespace GakuActors {
// Only the MCP worker waits. Each job owns its inputs and its reply, including
// when the caller times out while Unity is already inside BakeMesh.
class InspectionQueue {
    using Task=std::packaged_task<Json(bool)>;
    std::mutex mutex_;
    std::deque<std::shared_ptr<Task>> jobs_;
    std::atomic<bool> pending_{};
    bool stopped_{};
public:
    bool pending()const noexcept{return pending_.load(std::memory_order_acquire);}
    template<class Read>
    Json request(Read read,std::chrono::milliseconds timeout=std::chrono::seconds(3)){
        auto job=std::make_shared<Task>([read=std::move(read)](bool cancel)->Json{
            if(cancel)return {{"ok",false},{"error","shutting_down"}};
            return read();
        });
        auto result=job->get_future();
        {
            std::lock_guard lock(mutex_);
            if(stopped_)return {{"ok",false},{"error","shutting_down"}};
            if(jobs_.size()>=8)return {{"ok",false},{"error","inspection_busy"}};
            jobs_.push_back(job);
            pending_=true;
        }
        if(result.wait_for(timeout)!=std::future_status::ready){
            std::lock_guard lock(mutex_);
            std::erase(jobs_,job);
            pending_=!jobs_.empty();
            return {{"ok",false},{"error","inspection_timeout"}};
        }
        return result.get();
    }
    // Called once per eligible phase on Unity's main thread. Bound the work
    // per frame and never hold the queue lock while calling Unity.
    void runOne(){
        if(!pending())return;
        std::shared_ptr<Task> job;
        {
            std::lock_guard lock(mutex_);
            if(jobs_.empty())return;
            job=std::move(jobs_.front());
            jobs_.pop_front();
            pending_=!jobs_.empty();
        }
        (*job)(false);
    }
    void stop(){
        std::lock_guard lock(mutex_);
        stopped_=true;
        for(auto& job:jobs_)(*job)(true);
        jobs_.clear();
        pending_=false;
    }
};
}
