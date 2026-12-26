#pragma once
#include <windows.h>
#include <xmmintrin.h>
#include <atomic>
#include <vector>

namespace GakuActors {
// Queue pure CPU work only. Solvers own separate scratch buffers and no job
// outlives this call. The calling thread participates even if the pool is busy.
struct ContactBatch {
    struct Task {void* object;void (*run)(void*) noexcept;};
    std::vector<Task> tasks;
    std::atomic<size_t> next{0};
    unsigned mode{};
    template<class T> void add(T& object){
        static_assert(noexcept(object()));
        tasks.push_back({&object,[](void* p) noexcept {(*static_cast<T*>(p))();}});
    }
    void drain() noexcept {
        for(;;){
            auto i=next.fetch_add(1,std::memory_order_relaxed);
            if(i>=tasks.size())break;
            auto& task=tasks[i];task.run(task.object);
        }
    }
    static void CALLBACK worker(PTP_CALLBACK_INSTANCE,void* context,PTP_WORK) noexcept {
        auto& batch=*static_cast<ContactBatch*>(context);
        auto saved=_mm_getcsr();
        _mm_setcsr(batch.mode);
        batch.drain();
        _mm_setcsr(saved);
    }
    void solve() noexcept {
        next.store(0,std::memory_order_relaxed);
        mode=_mm_getcsr();
        auto work=tasks.size()>1?CreateThreadpoolWork(worker,this,nullptr):nullptr;
        if(work)for(size_t i=1;i<tasks.size()&&i<10;++i)SubmitThreadpoolWork(work);
        drain();
        if(work){
            WaitForThreadpoolWorkCallbacks(work,TRUE);
            CloseThreadpoolWork(work);
        }
    }
};
// Only CPU solvers may enter here. Both poses are sampled on the Unity
// thread, and both results are joined before any mesh or handle is touched.
template<class Skirt,class Hair>
void SolveContactPair(Skirt& skirt,Hair& hair) noexcept {
    struct Job {
        Skirt& skirt;
        unsigned mode;
        static void CALLBACK run(PTP_CALLBACK_INSTANCE,void* context,PTP_WORK) noexcept {
            auto& job=*static_cast<Job*>(context);
            unsigned saved=_mm_getcsr();
            _mm_setcsr(job.mode);
            job.skirt();
            _mm_setcsr(saved);
        }
    } job{skirt,_mm_getcsr()};
    static_assert(noexcept(skirt())&&noexcept(hair()));
    auto work=CreateThreadpoolWork(Job::run,&job,nullptr);
    if(!work){skirt();hair();return;}
    SubmitThreadpoolWork(work);
    hair();
    WaitForThreadpoolWorkCallbacks(work,FALSE);
    CloseThreadpoolWork(work);
}
}
