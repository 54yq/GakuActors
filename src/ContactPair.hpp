#pragma once
#include <windows.h>
#include <xmmintrin.h>
#include <atomic>
#include <array>
#include <bit>
#include <stdexcept>
#include <cstdint>
#include <vector>

namespace GakuActors {
// Queue pure CPU work only. Solvers own separate scratch buffers. The caller
// can sample another actor before joining, and participates if the pool is busy.
struct ContactBatch {
    static constexpr size_t maxWorkers=10;
    struct Task {void* object;void (*run)(void*) noexcept;};
    std::vector<Task> tasks;
    std::atomic<size_t> next{0};
    unsigned mode{};
    PTP_WORK work{};
    ~ContactBatch(){join();}
    template<class T> static Task bind(T& object) noexcept {
        static_assert(noexcept(object()));
        return {&object,[](void* p) noexcept {(*static_cast<T*>(p))();}};
    }
    template<class T> void add(T& object){tasks.push_back(bind(object));}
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
    // Task storage and the referenced solvers must remain stable until join.
    void start(bool assist=false) noexcept {
        if(work||tasks.empty())return;
        next.store(0,std::memory_order_relaxed);
        mode=_mm_getcsr();
        if(!assist||tasks.size()>1)work=CreateThreadpoolWork(worker,this,nullptr);
        if(!work){drain();return;}
        for(size_t i=assist?1:0;i<tasks.size()&&i<maxWorkers;++i)SubmitThreadpoolWork(work);
    }
    void join() noexcept {
        if(!work)return;
        drain();
        WaitForThreadpoolWorkCallbacks(work,TRUE);
        CloseThreadpoolWork(work);
        work=nullptr;
    }
    void solve() noexcept {start(true);join();}
};
// The two streams use independent solver storage. The render thread can
// publish the cloth while the same actor is still resolving hair contacts.
// Both batches join on destruction, before the referenced jobs go away.
struct ContactStreams {
    ContactBatch hair,skirt;
    template<class H,class S> void start(H* h,S* s){
        if(h)hair.add(*h);
        if(s)skirt.add(*s);
        hair.start();
        skirt.start();
    }
};
// Completion of a single, private CPU stream only signals eligibility.
// The caller still joins the job and performs every Unity upload itself.
// The two halves of the mask hold skirts, then hair for the same actors.
struct ContactUploads {
    static constexpr size_t width=ContactBatch::maxWorkers;
    static_assert(width*2<=32);
    using Bits=uint32_t;
    Bits pending{};
private:
    std::atomic<Bits> started{},ready{};
    struct Job {
        ContactUploads* owner;
        Bits bit;
        ContactBatch::Task task;
        void operator()() noexcept {
            owner->started.fetch_or(bit,std::memory_order_relaxed);
            task.run(task.object);
            owner->ready.fetch_or(bit,std::memory_order_release);
            owner->ready.notify_one();
        }
    };
    std::array<Job,2*width> jobs;
    template<class T> Job* track(size_t slot,T* task) noexcept {
        if(!task)return nullptr;
        const auto bit=Bits{1}<<slot;
        jobs[slot]={this,bit,ContactBatch::bind(*task)};
        pending|=bit;
        return &jobs[slot];
    }
public:
    // One queue per bounded SCSP group. Fixed slots match the driver's
    // original ordinal, even if the CPU jobs started in a different order.
    template<class H,class S> void start(ContactStreams& group,size_t index,H* hair,S* skirt){
        if(index>=width)throw std::out_of_range("SCSP contact stream");
        auto* h=track(width+index,hair);
        auto* s=track(index,skirt);
        group.start(h,s);
    }
    struct Item {size_t index;bool hair;};
    Item next() noexcept {
        if(!pending)return {width,false};
        // A skirt must be committed before the same actor's hair.
        const auto eligible=pending&~(pending<<width);
        for(;;){
            auto seen=ready.load(std::memory_order_acquire);
            auto available=eligible&seen;
            if(!available){
                // Never depend on a queued callback starting. If the pool
                // is busy the caller can claim the next job at join().
                if(started.load(std::memory_order_relaxed)&eligible){
                    ready.wait(seen,std::memory_order_acquire);
                    continue;
                }
                available=eligible;
            }
            size_t slot=std::countr_zero(available);
            pending&=~(Bits{1}<<slot);
            return {slot%width,slot>=width};
        }
    }
};
// Estimate the longer concurrent stream using only *finished* samples.
// This never decides whether a job runs, or which pose it uses.
struct ContactCost {
    uint64_t previousHair{},previousSkirt{},estimate{};
    void finish(uint64_t hair,uint64_t skirt) noexcept {
        const auto h=hair-previousHair,s=skirt-previousSkirt;
        previousHair=hair;previousSkirt=skirt;
        if(h||s)estimate=estimate/2+(h>s?h:s)/2;
    }
};

// Bounded, stable order for already independent SCSP carriers. The caller
// uses ordinal to address the original per-driver storage.
template<class T>
struct ContactOrder {
    struct Entry {T* item{};size_t ordinal{};uint64_t estimate{};};
    std::array<Entry,ContactBatch::maxWorkers> entries{};
    size_t count{};
    bool add(T& item,uint64_t estimate) noexcept {
        if(count>=entries.size())return false;
        auto i=count;
        while(i&&entries[i-1].estimate<estimate){
            entries[i]=entries[i-1];--i;
        }
        entries[i]={&item,count,estimate};++count;
        return true;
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
