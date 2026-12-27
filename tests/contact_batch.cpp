#include "ContactPair.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <stdexcept>
using namespace GakuActors;

struct Solver {
    std::atomic<int> calls{};
    int input{},staged{};
    unsigned rounding{};
    void operator()() noexcept {
        rounding=_mm_getcsr()&_MM_ROUND_MASK;
        staged=input*7;
        calls.fetch_add(1);
    }
};

int main(){
    const auto saved=_mm_getcsr();
    std::array<Solver,15> jobs;
    ContactCost timing;
    timing.finish(160,60);assert(timing.estimate==80);
    timing.finish(160,60);assert(timing.estimate==80); // paused
    timing.finish(180,100);assert(timing.estimate==60); // skirt took longer
    {
        // The heavy carrier starts early. Stable ties, hidden slots, paused
        // slots and partial startup do not change the publisher's indexes.
        ContactOrder<Solver> order;
        std::array<Solver,ContactBatch::maxWorkers> pose;
        for(size_t i=0;i<pose.size();++i){
            pose[i].input=static_cast<int>(i)+1;
            const auto cost=i==4?90u:i==1||i==3?70u:10u;
            if(!order.add(pose[i],cost))return 1;
        }
        if(order.add(jobs.front(),200))return 1;
        assert(order.count==pose.size());
        constexpr size_t expected[]={4,1,3,0,2,5,6,7,8,9};
        std::vector<ContactStreams> streams(pose.size());
        for(size_t i=0;i<order.count;++i){
            auto& slot=order.entries[i];auto j=slot.ordinal;
            assert(j==expected[i]&&slot.item==&pose[j]);
            if(j==1||j==6)continue;
            streams[j].start(slot.item,static_cast<Solver*>(nullptr));
        }
        for(size_t i=0;i<streams.size();++i){
            streams[i].hair.join();
            assert(pose[i].staged==(i==1||i==6?0:pose[i].input*7));
        }
    }
    auto check=[&](int i,int n){
        auto& job=jobs[i];
        assert(job.calls==n&&job.staged==job.input*7&&job.rounding==_MM_ROUND_DOWN);
    };
    _MM_SET_ROUNDING_MODE(_MM_ROUND_DOWN);
    for(int pass=1;pass<=150;++pass){
        // As in rendering, sample each driver in turn, dispatch only after
        // its inputs are complete, and consume results in driver order.
        std::vector<ContactBatch> groups(5);
        for(int i=0;i<5;++i){
            auto& group=groups[i];
            for(int k=0;k<3;++k){
                auto& job=jobs[3*i+k];
                job.input=i+pass*3+k;
                group.add(job);
            }
            group.start();
        }
        for(int i=0;i<5;++i){
            groups[i].join();
            groups[i].join();
            for(int j=3*i;j<3*i+3;++j)check(j,pass);
        }
    }
    // An exception sampling the next driver cannot leave work running after
    // the task storage goes out of scope.
    try{
        ContactBatch inFlight;
        for(auto& j:jobs)inFlight.add(j);
        inFlight.start();
        throw std::runtime_error("later sample failed");
    }catch(const std::runtime_error&){}
    for(int i=0;i<15;++i)check(i,151);
    ContactBatch one;
    one.add(jobs.front());
    one.start();one.join();check(0,152);
    one.solve();check(0,153);
    ContactBatch empty;
    empty.start();empty.join();empty.solve();
    // Independent SCSP streams. A face-less driver, a single active stream
    // and an idle driver must all leave the correct mesh ready this frame.
    for(int pass=0;pass<150;++pass){
        std::array<Solver,10> poses;
        std::vector<ContactStreams> streams(5);
        for(int i=0;i<5;++i){
            poses[i].input=pass*10+i;
            poses[i+5].input=pass*10+i+5;
            streams[i].start(i==1||i==3?nullptr:&poses[i],i==2||i==3?nullptr:&poses[i+5]);
        }
        for(int phase:{5,0})for(int i=0;i<5;++i){
            (phase?streams[i].skirt:streams[i].hair).join();
            bool active=phase?i!=2&&i!=3:i!=1&&i!=3;
            auto& p=poses[i+phase];
            assert(p.calls==int(active));
            assert(!active||(p.staged==7*p.input&&p.rounding==_MM_ROUND_DOWN));
        }
    }
    // The single visible SCSP actor follows the same overlap path after
    // the other actors leave the scene. It must never publish the hair
    // before the skirt, or let the next pose reuse either job too early.
    for(int pass=0;pass<100;++pass){
        ContactUploads uploads;
        ContactStreams streams;
        Solver hair,skirt;
        hair.input=pass+1;skirt.input=pass+2;
        const bool h=(pass%4)!=1,s=(pass%4)!=2;
        uploads.start(streams,0,h?&hair:nullptr,s?&skirt:nullptr);
        int count=0;
        while(uploads.pending){
            auto item=uploads.next();
            assert(item.index==0&&item.hair==(!s||count!=0));
            auto& job=item.hair?hair:skirt;
            (item.hair?streams.hair:streams.skirt).join();
            assert(job.calls==1&&job.staged==7*job.input);
            ++count;
        }
        assert(count==int(h)+int(s)&&hair.calls==int(h)&&skirt.calls==int(s));
    }
    // The fastest job may be hair, but it must not jump over that
    // driver's skirt. No unstarted callback is needed for progress.
    {
        ContactUploads queue;
        Solver a,b,c;
        ContactStreams first,other;
        queue.start(first,0,&a,&b);
        queue.start(other,1,&c,static_cast<Solver*>(nullptr));
        first.hair.join();other.hair.join();first.skirt.join();
        auto x=queue.next();assert(!x.hair&&x.index==0);
        x=queue.next();assert(x.hair&&x.index==0);
        x=queue.next();assert(x.hair&&x.index==1);
        assert(!queue.pending&&queue.next().index==ContactUploads::width);
        assert(a.calls==1&&b.calls==1&&c.calls==1);
        bool rejected=false;
        try{queue.start(other,ContactUploads::width,&a,&b);}catch(const std::out_of_range&){rejected=true;}
        assert(rejected&&!queue.pending);
    }
    // Force the first actor to finish later. Another finished mesh can
    // be published without waiting for the blocked actor.
    {
        struct Slow {
            HANDLE opened,release;
            void operator()() noexcept{
                SetEvent(opened);WaitForSingleObject(release,2000);
            }
        };
        HANDLE opened=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        HANDLE release=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        assert(opened&&release);
        Slow slow{opened,release};Solver hair,other;
        ContactUploads uploads;
        ContactStreams a,b;
        uploads.start(a,0,&hair,&slow);
        uploads.start(b,1,&other,static_cast<Solver*>(nullptr));
        a.hair.join();b.hair.join();
        if(a.skirt.work&&WaitForSingleObject(opened,500)==WAIT_OBJECT_0){
            auto x=uploads.next();assert(x.index==1&&x.hair);
        }
        SetEvent(release);a.skirt.join();
        auto x=uploads.next();assert(x.index==0&&!x.hair);
        x=uploads.next();assert(x.index==0&&x.hair);
        if(uploads.pending){x=uploads.next();assert(x.index==1&&x.hair);}
        assert(!uploads.pending);
        CloseHandle(release);CloseHandle(opened);
    }
    for(int pass=0;pass<180;pass++){
        constexpr size_t width=ContactUploads::width;
        std::array<Solver,width*2> data;
        std::array<bool,width*2> expected{},seen{};
        ContactUploads uploads;
        std::array<ContactStreams,width> groups;
        for(size_t n=0;n<width;n++){
            size_t i=(n*3+pass)%width;
            expected[i]=(i+pass)%4!=0;expected[i+width]=(i+pass)%3!=2;
            data[i].input=int(i)+pass;data[i+width].input=int(i+width)+pass;
            uploads.start(groups[i],i,expected[i+width]?&data[i+width]:nullptr,expected[i]?&data[i]:nullptr);
        }
        while(uploads.pending){
            auto [i,hair]=uploads.next();assert(i<width);
            if(hair)assert(!expected[i]||seen[i]);
            auto j=i+(hair?width:0);
            assert(!seen[j]&&expected[j]);
            (hair?groups[i].hair:groups[i].skirt).join();seen[j]=true;
            auto& v=data[j];
            assert(v.calls==1&&v.staged==7*v.input&&v.rounding==_MM_ROUND_DOWN);
        }
        assert(expected==seen);
    }
    {
        Solver hair,skirt;
        try{
            ContactUploads uploads;
            ContactStreams group;
            uploads.start(group,0,&hair,&skirt);
            throw std::runtime_error("cancel before publication");
        }catch(const std::runtime_error&){}
        assert(hair.calls==1&&skirt.calls==1);
    }
    try{
        ContactStreams streams;
        streams.start(&jobs[0],&jobs[1]);
        streams.skirt.join();
        throw std::runtime_error("interrupted before hair publication");
    }catch(const std::runtime_error&){}
    check(0,154);check(1,152);
    assert((_mm_getcsr()&_MM_ROUND_MASK)==_MM_ROUND_DOWN);
    _mm_setcsr(saved);
    puts("Asynchronous contact batches, ready uploads, ordered join, unwind, reuse and FP mode passed");
}
