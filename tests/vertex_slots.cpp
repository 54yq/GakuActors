#define CINTERFACE
#define D3D11_NO_HELPERS
#include <d3d11_4.h>
#include <cstddef>
#include <cstdio>
using S=ID3D11DeviceContext4Vtbl;
static_assert(offsetof(S,DrawIndexed)==12*sizeof(void*));
static_assert(offsetof(S,DrawIndexedInstanced)==20*sizeof(void*));
static_assert(offsetof(S,Unmap)==15*sizeof(void*));
static_assert(offsetof(S,CopySubresourceRegion)==46*sizeof(void*));
static_assert(offsetof(S,CopyResource)==47*sizeof(void*));
static_assert(offsetof(S,UpdateSubresource)==48*sizeof(void*));
static_assert(offsetof(S,CopyStructureCount)==49*sizeof(void*));
static_assert(offsetof(S,ExecuteCommandList)==58*sizeof(void*));
static_assert(offsetof(S,CopySubresourceRegion1)==115*sizeof(void*));
static_assert(offsetof(S,UpdateSubresource1)==116*sizeof(void*));
static_assert(offsetof(S,DiscardResource)==117*sizeof(void*));
static_assert(offsetof(S,CopyTiles)==136*sizeof(void*));
int main(){std::puts("D3D11 vtable: all twelve offsets matched Windows SDK");}
