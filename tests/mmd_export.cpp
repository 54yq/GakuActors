// Test-only motion capture provider for a private MMD 9.32 x64 copy.
// No hardware, tracking or changes to the animation. Query on the host thread.
#include <windows.h>
#include <d3d9.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <cmath>
namespace fs=std::filesystem;
extern "C" {
__declspec(dllimport) float ExpGetFrameTime();
__declspec(dllimport) int ExpGetPmdNum();
__declspec(dllimport) int ExpGetPmdBoneNum(int);
__declspec(dllimport) D3DMATRIX ExpGetPmdBoneWorldMat(int,int);
__declspec(dllimport) int ExpGetPmdMorphNum(int);
__declspec(dllimport) float ExpGetPmdMorphValue(int,int);
__declspec(dllimport) int ExpGetPmdMatNum(int);
__declspec(dllimport) D3DMATERIAL9 ExpGetPmdMaterial(int,int);
}
static fs::path dir;
static void sample() noexcept {
    try {
        if(dir.empty()||!fs::exists(dir/L"request")||ExpGetPmdNum()!=1)return;
        const float t=ExpGetFrameTime();
        const int b=ExpGetPmdBoneNum(0),m=ExpGetPmdMorphNum(0),s=ExpGetPmdMatNum(0);
        if(b<=0||b>65536||m<0||m>65536||s<=0||s>4096)return;
        std::ofstream o(dir/L"sample.tmp",std::ios::binary);
        o<<std::setprecision(9)<<t<<" "<<b<<" "<<m<<" "<<s<<"\n";
        for(int i=0;i<b;++i){
            auto matrix=ExpGetPmdBoneWorldMat(0,i);
            for(auto& row:matrix.m)for(float f:row)o<<f<<" ";
            o<<"\n";
        }
        for(int i=0;i<m;++i)o<<ExpGetPmdMorphValue(0,i)<<" ";
        o<<"\n";
        for(int i=0;i<s;++i){
            auto mat=ExpGetPmdMaterial(0,i);
            for(auto c:{mat.Diffuse,mat.Ambient,mat.Specular,mat.Emissive})
                o<<c.r<<" "<<c.g<<" "<<c.b<<" "<<c.a<<" ";
            o<<mat.Power<<"\n";
        }
        o.close();
        if(o){fs::rename(dir/L"sample.tmp",dir/L"sample.txt");fs::remove(dir/L"request");}
    }catch(...){}
}
#define PROVIDER extern "C" void __stdcall
extern "C" bool __stdcall OpenNIInit(HWND,bool,IDirect3DDevice9*,wchar_t*,char*){
    wchar_t exe[MAX_PATH]{};
    if(!GetModuleFileNameW(nullptr,exe,MAX_PATH))return false;
    dir=fs::path(exe).parent_path()/L"Frames";
    if(!fs::is_directory(dir)){dir.clear();return false;}
    sample();return true;
}
PROVIDER OpenNIGetVersion(float* v){*v=1.30f;}
PROVIDER OpenNIClean(){dir.clear();}
PROVIDER OpenNIIsTracking(bool* active){*active=false;sample();}
struct D3DXVECTOR3;
PROVIDER OpenNIGetSkeltonJointPosition(int,D3DXVECTOR3*){}
PROVIDER OpenNIDrawDepthMap(bool){sample();}
PROVIDER OpenNIDepthTexture(IDirect3DTexture9** p){*p=nullptr;}
