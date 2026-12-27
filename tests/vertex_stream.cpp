#include "ExternalVertexStream.hpp"
#include <array>
#include <cassert>
#include <cstring>
#include <cstdio>

#pragma comment(lib,"d3d11.lib")
using namespace GakuActors::VertexStream;
static int acquired{},released{},forwarded{};
static bool conflict=true,blockWrites;
static int writerRequests;
static Buffer* expected;
static void STDMETHODCALLTYPE indexed(Context* c,UINT n,UINT,INT){
    assert(n>0);
    ComPtr<Buffer> actual;
    c->IAGetVertexBuffers(0,1,&actual,nullptr,nullptr);
    assert(actual.Get()==expected);
    ++forwarded;
}
static void STDMETHODCALLTYPE many(Context* c,UINT n,UINT,UINT s,INT b,UINT i){
    assert(i==7);
    indexed(c,n,s,b);
}
static GakuStatus lease(void*,uint32_t count,const GakuHookRequest* req){
    if(count==Writes::targets.size()){
        ++writerRequests;
        if(blockWrites)return GAKU_E_CONFLICT;
        for(unsigned i=0;i<count;++i){
            for(unsigned j=0;j<i;++j)assert(req[i].target!=req[j].target);
            *req[i].original=req[i].target;
        }
        return GAKU_OK;
    }
    ++acquired;
    assert(count==2&&req[0].target!=req[1].target);
    if(conflict)return GAKU_E_CONFLICT;
    *req[0].original=reinterpret_cast<void*>(indexed);
    *req[1].original=reinterpret_cast<void*>(many);
    return GAKU_OK;
}
static GakuStatus release(void*,void* address){
    assert(address);
    ++released;
    return GAKU_OK;
}

int main(int argc,char**){
    blockWrites=argc>1;
    ComPtr<ID3D11Device> device;
    ComPtr<Context> c;
    auto hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
                              D3D11_SDK_VERSION,&device,nullptr,&c);
    assert(SUCCEEDED(hr));
    auto make=[&](UINT bytes,UINT flags,D3D11_USAGE usage=D3D11_USAGE_DEFAULT){
        D3D11_BUFFER_DESC d{};
        d.ByteWidth=bytes;d.Usage=usage;d.BindFlags=flags;
        if(usage==D3D11_USAGE_DYNAMIC)d.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        if(usage==D3D11_USAGE_STAGING)d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<Buffer> b;
        assert(SUCCEEDED(device->CreateBuffer(&d,nullptr,&b)));
        return b;
    };
    constexpr UINT vertices=2048,bytes=40*vertices,indices=3072;
    auto ib=make(indices*2,D3D11_BIND_INDEX_BUFFER);
    auto other=make(indices*2,D3D11_BIND_INDEX_BUFFER);
    auto src=make(bytes,D3D11_BIND_VERTEX_BUFFER,D3D11_USAGE_DYNAMIC);
    auto aux=make(vertices*12,D3D11_BIND_VERTEX_BUFFER);
    auto fixed=make(bytes,D3D11_BIND_VERTEX_BUFFER);
    auto read=make(bytes,0,D3D11_USAGE_STAGING);
    auto g=std::make_shared<Group>();
    assert(!g->add(src.Get(),vertices)&&!g->add(nullptr,vertices));
    assert(!g->add(ib.Get(),512)&&!g->add(ib.Get(),65536));
    assert(g->add(ib.Get(),vertices)&&!g->add(ib.Get(),vertices));
    auto local=g->parts.at(ib.Get()).local;
    assert(!publish(g)&&!acquired);
    hooks.acquireBatch=lease;
    hooks.release=release;
    assert(!publish(g)&&acquired==1&&!active.load());
    conflict=false;
    assert(publish(g)&&acquired==2);
    auto second=std::make_shared<Group>();
    assert(second->add(other.Get(),vertices)&&publish(second)&&acquired==2);
    assert(!publish(g));
    assert(writerRequests==1&&g->tracking==!blockWrites&&second->tracking==g->tracking);
    remove(second);
    auto bind=[&](Buffer* b,UINT stride=40,UINT offset=0){
        Buffer* streams[]{b,aux.Get()};
        UINT strides[]{stride,12},offsets[]{offset,4};
        c->IASetVertexBuffers(0,2,streams,strides,offsets);
    };
    auto verify=[&]{
        ComPtr<Buffer> a,b;
        UINT sa{},sb{},oa{},ob{};
        c->IAGetVertexBuffers(0,1,&a,&sa,&oa);
        c->IAGetVertexBuffers(1,1,&b,&sb,&ob);
        assert(a.Get()==src.Get()&&sa==40&&!oa);
        assert(b.Get()==aux.Get()&&sb==12&&ob==4);
    };
    auto set=[&](Buffer* b){c->IASetIndexBuffer(b,DXGI_FORMAT_R16_UINT,0);};
    set(other.Get());bind(src.Get());expected=src.Get();
    draw(c.Get(),indices,0,0);
    set(ib.Get());
    draw(c.Get(),indices,1,0);
    draw(c.Get(),indices-3,0,0);
    draw(c.Get(),indices,0,4);
    instanced(c.Get(),indices,2,0,0,7);
    bind(src.Get(),24);draw(c.Get(),indices,0,0);
    bind(src.Get(),40,4);draw(c.Get(),indices,0,0);
    bind(fixed.Get());expected=fixed.Get();draw(c.Get(),indices,0,0);
    assert(!g->draws&&forwarded==8);
    bind(src.Get());
    std::array<unsigned char,bytes> data{};
    for(unsigned step=0;step<3;++step){
        for(UINT i=0;i<bytes;++i)data[i]=static_cast<unsigned char>((1+i)*(step+7)+step);
        D3D11_MAPPED_SUBRESOURCE m{};
        assert(SUCCEEDED(c->Map(src.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&m)));
        std::memcpy(m.pData,data.data(),bytes);
        if(blockWrites)c->Unmap(src.Get(),0);
        else Writes::Unmap::call(c.Get(),src.Get(),0);
        expected=local.Get();
        draw(c.Get(),indices,0,0);
        verify();
        instanced(c.Get(),indices,1,0,0,7);
        verify();
        c->CopyResource(read.Get(),local.Get());
        assert(SUCCEEDED(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m)));
        assert(!std::memcmp(m.pData,data.data(),bytes));
        c->Unmap(read.Get(),0);
    }
    assert(forwarded==14&&g->draws==6);
    assert(g->copies==(blockWrites?6:3)&&g->bytes==g->copies*bytes);
    if(!blockWrites){
        auto check=[&](uint64_t copies){
            expected=local.Get();
            draw(c.Get(),indices,0,0);
            verify();
            assert(g->copies==copies);
            c->CopyResource(read.Get(),local.Get());
            D3D11_MAPPED_SUBRESOURCE m{};
            assert(SUCCEEDED(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m)));
            assert(!std::memcmp(m.pData,data.data(),bytes));
            c->Unmap(read.Get(),0);
        };
        check(3);
        Writes::boundary();
        check(4);
        D3D11_MAPPED_SUBRESOURCE m{};
        assert(SUCCEEDED(c->Map(src.Get(),0,D3D11_MAP_WRITE_NO_OVERWRITE,0,&m)));
        data[106]=173;
        static_cast<unsigned char*>(m.pData)[106]=data[106];
        Writes::Unmap::call(c.Get(),src.Get(),0);
        check(5);
        check(5);
        ComPtr<Context> deferred;
        assert(SUCCEEDED(device->CreateDeferredContext(0,&deferred)));
        assert(SUCCEEDED(deferred->Map(src.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&m)));
        data.fill(19);
        std::memcpy(m.pData,data.data(),bytes);
        deferred->Unmap(src.Get(),0);
        ComPtr<ID3D11CommandList> list;
        assert(SUCCEEDED(deferred->FinishCommandList(FALSE,&list)));
        Writes::Execute::call(c.Get(),list.Get(),TRUE);
        check(6);
        check(6);
        auto sameSize=make(bytes,D3D11_BIND_VERTEX_BUFFER,D3D11_USAGE_DYNAMIC);
        assert(SUCCEEDED(c->Map(sameSize.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&m)));
        data.fill(121);
        std::memcpy(m.pData,data.data(),bytes);
        c->Unmap(sameSize.Get(),0);
        bind(sameSize.Get());
        draw(c.Get(),indices,0,0);
        assert(g->copies==7);
        bind(src.Get());
        data.fill(19);
        check(8);
        auto stamp=Writes::sample(fixed.Get());
        Writes::Copy::call(c.Get(),fixed.Get(),src.Get());
        assert(stamp!=Writes::sample(fixed.Get()));
        stamp=Writes::sample(fixed.Get());
        Writes::Region::call(c.Get(),fixed.Get(),0,0,0,0,src.Get(),0,nullptr);
        assert(stamp!=Writes::sample(fixed.Get()));
        ComPtr<ID3D11DeviceContext1> extended;
        assert(SUCCEEDED(c.As(&extended)));
        stamp=Writes::sample(fixed.Get());
        Writes::Region1::call(extended.Get(),fixed.Get(),0,0,0,0,src.Get(),0,nullptr,0);
        assert(stamp!=Writes::sample(fixed.Get()));
        stamp=Writes::sample(fixed.Get());
        Writes::Update::call(c.Get(),fixed.Get(),0,nullptr,data.data(),bytes,bytes);
        assert(stamp!=Writes::sample(fixed.Get()));
        stamp=Writes::sample(fixed.Get());
        Writes::Update1::call(extended.Get(),fixed.Get(),0,nullptr,data.data(),bytes,bytes,0);
        assert(stamp!=Writes::sample(fixed.Get()));
        stamp=Writes::sample(fixed.Get());
        Writes::Discard::call(extended.Get(),fixed.Get());
        assert(stamp!=Writes::sample(fixed.Get()));
    }
    int before=forwarded;
    {
        Binding inFlight(c.Get(),indices,1,0,0);
        remove(g);
        assert(!active.load());
        indexed(c.Get(),indices,0,0);
    }
    verify();
    expected=src.Get();
    draw(c.Get(),indices,0,0);
    shutdown();
    assert(released==(blockWrites?2:12)&&!enabled());
    instanced(c.Get(),indices,1,0,0,7);
    verify();
    assert(forwarded==before+3);
    std::puts(blockWrites?"Writer conflict: copied every draw":"Writes: same-pointer DISCARD, NO_OVERWRITE, command list, frame boundary and buffer swap passed");
    puts("WARP vertex streams: registration, conflict, forwarding, DISCARD, full readback, state restoration and teardown passed");
}
