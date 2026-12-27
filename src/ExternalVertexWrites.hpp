#pragma once
#include <GakuPlugin.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <tuple>

namespace GakuActors::VertexStream::Writes {
// The source is an ordinary, CPU-writable DYNAMIC buffer bound *only* as
// a vertex stream. No UAV, render target, tiled, shared, SO or texture
// bindings are eligible. The only cache lifetime is within an engine tick.
struct Version {
    uint64_t epoch{},write{};
    bool operator==(const Version&)const=default;
};
inline std::atomic<uint64_t> epoch{1};
inline std::array<std::atomic<uint64_t>,8192> revisions{};
inline auto& counter(ID3D11Resource* p) noexcept {
    auto v=reinterpret_cast<uintptr_t>(p);
    // A collision invalidates both buffers. It can never hide an update.
    return revisions[((v>>4)^(v>>17))&(revisions.size()-1)];
}
inline Version sample(ID3D11Resource* p) noexcept {
    return {epoch.load(std::memory_order_acquire),counter(p).load(std::memory_order_acquire)};
}
inline void boundary() noexcept {epoch.fetch_add(1,std::memory_order_release);}

// Derive the calling convention and parameter types from the SDK declarations.
// Never examine pixels or mapped memory. A deferred list can modify any buffer.
template<unsigned Slot,int Destination,class Method> struct Watch;
template<unsigned Slot,int Destination,class C,class... Args>
struct Watch<Slot,Destination,void (STDMETHODCALLTYPE C::*)(Args...)> {
    using Fn=void (STDMETHODCALLTYPE *)(C*,Args...);
    static inline void* original{};
    static void STDMETHODCALLTYPE call(C* ctx,Args... args) {
        reinterpret_cast<Fn>(original)(ctx,args...);
        if constexpr(Destination<0)boundary();
        else counter(std::get<Destination>(std::tie(args...))).fetch_add(1,std::memory_order_release);
    }
    static GakuHookRequest request(void** table) noexcept {
        return {table[Slot],reinterpret_cast<void*>(&call),&original};
    }
};

using Unmap=Watch<15,0,decltype(&ID3D11DeviceContext::Unmap)>;
using Region=Watch<46,0,decltype(&ID3D11DeviceContext::CopySubresourceRegion)>;
using Copy=Watch<47,0,decltype(&ID3D11DeviceContext::CopyResource)>;
using Update=Watch<48,0,decltype(&ID3D11DeviceContext::UpdateSubresource)>;
using Count=Watch<49,0,decltype(&ID3D11DeviceContext::CopyStructureCount)>;
using Execute=Watch<58,-1,decltype(&ID3D11DeviceContext::ExecuteCommandList)>;
using Region1=Watch<115,0,decltype(&ID3D11DeviceContext1::CopySubresourceRegion1)>;
using Update1=Watch<116,0,decltype(&ID3D11DeviceContext1::UpdateSubresource1)>;
using Discard=Watch<117,0,decltype(&ID3D11DeviceContext1::DiscardResource)>;
// CopyTiles can write its non-tiled buffer, depending on the direction.
using Tiles=Watch<136,3,decltype(&ID3D11DeviceContext2::CopyTiles)>;

inline std::array<void*,10> targets{};
inline bool attempted{};
template<class T> inline bool same(ID3D11DeviceContext* context,bool required) noexcept {
    Microsoft::WRL::ComPtr<T> p;
    auto hr=context->QueryInterface(IID_PPV_ARGS(&p));
    return hr==E_NOINTERFACE?!required:SUCCEEDED(hr)&&p.Get()==context;
}
inline bool acquire(const GakuHookService& hooks,ID3D11DeviceContext* ctx) noexcept {
    // Only enable reuse when every supported context revision shares the
    // exact interface. The ordinary draw path works even without D3D11.2.
    if(!same<ID3D11DeviceContext>(ctx,true)||!same<ID3D11DeviceContext1>(ctx,true)||
       !same<ID3D11DeviceContext2>(ctx,true)||!same<ID3D11DeviceContext3>(ctx,false)||
       !same<ID3D11DeviceContext4>(ctx,false))return false;
    auto t=*reinterpret_cast<void***>(ctx);
    const GakuHookRequest batch[]{
        Unmap::request(t),Region::request(t),Copy::request(t),Update::request(t),
        Count::request(t),Execute::request(t),Region1::request(t),Update1::request(t),
        Discard::request(t),Tiles::request(t)
    };
    static_assert(std::size(batch)==targets.size());
    if(!attempted){
        attempted=true;
        if(hooks.acquireBatch(hooks.context,uint32_t(targets.size()),batch)!=GAKU_OK)return false;
        for(size_t j=0;j<targets.size();++j)targets[j]=batch[j].target;
    }
    for(size_t j=0;j<targets.size();++j)if(!targets[j]||targets[j]!=batch[j].target)return false;
    return true;
}
inline void release(const GakuHookService& hooks) noexcept {
    boundary();
    for(auto& t:targets)if(t&&hooks.release&&hooks.release(hooks.context,t)==GAKU_OK)t=nullptr;
    // Keep the originals alive for in-flight callbacks.
}
} // namespace GakuActors::VertexStream::Writes
