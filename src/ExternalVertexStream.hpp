#pragma once
#include <GakuPlugin.h>
#include <GakuIndexedDraw.h>
#include "ExternalVertexWrites.hpp"
#include <wrl/client.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>

namespace GakuActors::VertexStream {
using Microsoft::WRL::ComPtr;
using Buffer=ID3D11Buffer;
using Context=ID3D11DeviceContext;

// Unity's CPU-skinned stream can live in write-combined host memory. Use a
// device buffer for repeated indexed reads. Never map the source for reading,
// change its contents, re-pack a vertex or touch a material or shadow pass.
struct Part {
    ComPtr<Buffer> index,local,previous;
    Writes::Version version{};
    // A strong reference prevents a released buffer address from being
    // recycled for a different allocation between two draws.
    bool reusable{};
    UINT indexCount{},vertices{};
};
struct Group {
    ComPtr<Context> context;
    std::unordered_map<Buffer*,Part> parts;
    std::atomic<uint64_t> draws{},copies{},bytes{};
    std::atomic_flag drawing{};
    bool tracking{};
    bool add(Buffer* index,UINT vertices){
        if(!index||vertices<1024||vertices>65535||parts.contains(index))return false;
        D3D11_BUFFER_DESC ib{};
        index->GetDesc(&ib);
        if(ib.BindFlags!=D3D11_BIND_INDEX_BUFFER||ib.ByteWidth<4096||ib.ByteWidth%2||
           ib.CPUAccessFlags||ib.MiscFlags)return false;
        ComPtr<ID3D11Device> device;
        index->GetDevice(&device);
        if(!device)return false;
        ComPtr<Context> direct;
        device->GetImmediateContext(&direct);
        if(!direct||(context&&direct.Get()!=context.Get()))return false;
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=vertices*40;
        desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
        desc.Usage=D3D11_USAGE_DEFAULT;
        Part p;
        if(FAILED(device->CreateBuffer(&desc,nullptr,&p.local)))return false;
        p.index=index;
        p.indexCount=ib.ByteWidth/2;
        p.vertices=vertices;
        context=std::move(direct);
        parts.emplace(index,std::move(p));
        return true;
    }
};

// Published only on the Unity thread. A draw keeps a strong reference across
// actor removal. Holding the index buffer prevents accidental pointer reuse.
using Owner=std::shared_ptr<Group>;
using Registry=std::unordered_map<Buffer*,Owner>;
inline std::atomic<std::shared_ptr<const Registry>> active;
inline GakuHookService hooks{};
inline void *targets[2]{},*originals[2]{};
inline std::atomic<GakuIndexedTriangleFn> triangle{};

class Binding {
    Owner owner;
    ComPtr<Buffer> source;
    Context* restore{};
    UINT stride{},offset{};
public:
    Binding(Context* c,UINT n,UINT instances,UINT start,INT base) noexcept {
        if(n<2048||instances!=1||start||base)return;
        auto snapshot=active.load(std::memory_order_acquire);
        if(!snapshot)return;
        ComPtr<Buffer> index;
        UINT ibOffset{};
        DXGI_FORMAT format{};
        c->IAGetIndexBuffer(&index,&format,&ibOffset);
        if(!index||ibOffset||format!=DXGI_FORMAT_R16_UINT)return;
        auto found=snapshot->find(index.Get());
        if(found==snapshot->end()||found->second->context.Get()!=c)return;
        if(found->second->drawing.test_and_set(std::memory_order_acquire))return;
        owner=found->second;
        auto& p=owner->parts.find(index.Get())->second;
        if(n!=p.indexCount)return;
        c->IAGetVertexBuffers(0,1,&source,&stride,&offset);
        if(!source||stride!=40||offset||source.Get()==p.local.Get())return;
        D3D11_BUFFER_DESC d{};
        source->GetDesc(&d);
        if(d.ByteWidth!=p.vertices*stride||d.BindFlags!=D3D11_BIND_VERTEX_BUFFER||
           d.Usage!=D3D11_USAGE_DYNAMIC||d.CPUAccessFlags!=D3D11_CPU_ACCESS_WRITE||d.MiscFlags)return;
        // Frame boundaries, command lists and destination writes invalidate
        // cached data. Noncanonical interfaces and lease conflicts always copy.
        bool track=owner->tracking;
        if(track&&source.Get()!=p.previous.Get()){
            ComPtr<ID3D11Resource> resource;
            p.reusable=SUCCEEDED(source.As(&resource))&&resource.Get()==source.Get();
            p.previous=source;
            p.version={};
        }
        track=track&&p.reusable;
        auto stamp=track?Writes::sample(source.Get()):Writes::Version{};
        if(!track||stamp!=p.version){
            c->CopyResource(p.local.Get(),source.Get());
            p.version=stamp;
            owner->copies.fetch_add(1,std::memory_order_relaxed);
            owner->bytes.fetch_add(d.ByteWidth,std::memory_order_relaxed);
        }
        owner->draws.fetch_add(1,std::memory_order_relaxed);
        c->IASetVertexBuffers(0,1,p.local.GetAddressOf(),&stride,&offset);
        restore=c;
    }
    Binding(const Binding&)=delete;
    Binding& operator=(const Binding&)=delete;
    ~Binding(){
        if(restore)restore->IASetVertexBuffers(0,1,source.GetAddressOf(),&stride,&offset);
        if(owner)owner->drawing.clear(std::memory_order_release);
    }
};

template<class Draw>
inline void dispatch(Context* c,UINT n,UINT instances,UINT start,INT base,Draw original){
    // The fullscreen triangle and the large skinned mesh paths are disjoint.
    // Never query the host, allocate a callback list or lock across a draw.
    if(n==3&&instances==1){
        if(auto callback=triangle.load(std::memory_order_acquire)){
            struct Call {
                Draw& original;
                bool issued=false;
                static void issue(void* p){
                    auto& call=*static_cast<Call*>(p);
                    if(!std::exchange(call.issued,true))call.original();
                }
            } call{original};
            try {callback(c,Call::issue,&call);} catch(...) {}
            if(!call.issued)Call::issue(&call);
            return;
        }
    }
    Binding binding(c,n,instances,start,base);
    original();
}
inline void STDMETHODCALLTYPE draw(Context* c,UINT n,UINT start,INT base){
    dispatch(c,n,1,start,base,[&]{
        reinterpret_cast<decltype(&draw)>(originals[0])(c,n,start,base);
    });
}
inline void STDMETHODCALLTYPE instanced(Context* c,UINT n,UINT count,UINT start,INT base,UINT first){
    dispatch(c,n,count,start,base,[&]{
        reinterpret_cast<decltype(&instanced)>(originals[1])(c,n,count,start,base,first);
    });
}

inline bool enabled() noexcept {return hooks.acquireBatch&&hooks.release;}
inline GakuStatus ensureIndexed(Context* c) noexcept {
    if(!c)return GAKU_E_INVALID_ARGUMENT;
    if(!enabled())return GAKU_E_UNAVAILABLE;
    auto table=*reinterpret_cast<void***>(c);
    if(targets[0]||targets[1])
        return targets[0]==table[12]&&targets[1]==table[20]?GAKU_OK:GAKU_E_CONFLICT;
    GakuHookRequest batch[]{
        {table[12],reinterpret_cast<void*>(&draw),&originals[0]},
        {table[20],reinterpret_cast<void*>(&instanced),&originals[1]}
    };
    auto status=hooks.acquireBatch(hooks.context,2,batch);
    if(status==GAKU_OK)for(int i=0;i<2;++i)targets[i]=batch[i].target;
    return status;
}
inline GakuStatus attach(Context* c,GakuIndexedTriangleFn callback) noexcept {
    if(!callback)return GAKU_E_INVALID_ARGUMENT;
    auto prior=triangle.load(std::memory_order_acquire);
    if(prior&&prior!=callback)return GAKU_E_CONFLICT;
    auto status=ensureIndexed(c);
    if(status==GAKU_OK)triangle.store(callback,std::memory_order_release);
    return status;
}
inline GakuStatus detach(GakuIndexedTriangleFn callback) noexcept {
    if(!callback)return GAKU_E_INVALID_ARGUMENT;
    return triangle.compare_exchange_strong(callback,nullptr)?GAKU_OK:GAKU_E_CONFLICT;
}
inline bool publish(const Owner& group){
    if(!enabled()||!group||group->parts.empty()||!group->context)return false;
    auto snapshot=active.load(std::memory_order_acquire);
    auto next=snapshot?std::make_shared<Registry>(*snapshot):std::make_shared<Registry>();
    for(auto& [ib,part]:group->parts)
        if(!next->emplace(ib,group).second)return false;
    if(ensureIndexed(group->context.Get())!=GAKU_OK)return false;
    group->tracking=Writes::acquire(hooks,group->context.Get());
    active.store(std::move(next),std::memory_order_release);
    return true;
}
inline void remove(Owner& group) noexcept {
    if(!group)return;
    try{
        auto snapshot=active.load(std::memory_order_acquire);
        if(snapshot){
            auto next=std::make_shared<Registry>();
            for(auto& [ib,owner]:*snapshot)if(owner!=group)next->emplace(ib,owner);
            if(next->empty())next.reset();
            active.store(std::move(next),std::memory_order_release);
        }
    }catch(...){active.store({},std::memory_order_release);}
    group.reset();
}
inline void shutdown() noexcept {
    triangle.store(nullptr,std::memory_order_release);
    active.store({},std::memory_order_release);
    for(auto& t:targets)if(t&&hooks.release&&hooks.release(hooks.context,t)==GAKU_OK)t=nullptr;
    Writes::release(hooks);
    hooks={};
    // Loader retains trampolines for an in-flight call after release.
}
}
