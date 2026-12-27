#pragma once
#include "../../src/ExternalEyeHighlight.hpp"
#include <algorithm>
#include <gdiplus.h>
#include <memory>
#pragma comment(lib,"gdiplus.lib")

inline bool StartExternalGdi(){
    using namespace Gdiplus;
    struct Session{
        ULONG_PTR token{};
        Session(){GdiplusStartupInput opts;GdiplusStartup(&token,&opts,nullptr);}
        ~Session(){if(token)GdiplusShutdown(token);}
    };
    static Session session;
    return session.token!=0;
}
struct PreviewTexture {
    int w=1,h=1;
    std::vector<UINT> pixels{0xffffffff};
};
using PreviewTextures=std::map<std::filesystem::path,PreviewTexture>;
// GDI+ can report success for a truncated scan and fill the missing pixels.
// Require a real end marker while permitting metadata after the image.
inline bool CompleteExternalImage(const std::filesystem::path& path,bool png){
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    auto size=input.tellg();
    if(size<12||size>32*1024*1024)return false;
    if(png){
        input.seekg(8);
        unsigned char header[8];
        while(input.read(reinterpret_cast<char*>(header),sizeof(header))){
            uint32_t length=0;
            for(int i=0;i<4;++i)length=(length<<8)|header[i];
            if(!std::memcmp(header+4,"IEND",4)){
                char crc[4];
                return !length&&input.read(crc,4)&&!std::memcmp(crc,"\xae\x42\x60\x82",4);
            }
            if(length>32*1024*1024)return false;
            input.seekg(length+4,std::ios::cur);
        }
        return false;
    }
    input.seekg(0);
    std::string bytes(size_t(size),'\0');
    if(!input.read(bytes.data(),bytes.size()))return false;
    // An embedded thumbnail may have its own EOI before the main scan.
    auto end=bytes.rfind("\xff\xd9");
    return end!=bytes.npos&&bytes.rfind("\xff\xda")<end;
}
inline bool ReadExternalTexture(const std::filesystem::path& path,PreviewTexture& imageData,size_t maxBytes=SIZE_MAX){
    using namespace Gdiplus;
    if(!StartExternalGdi())return false;
    Bitmap image(path.c_str());
    GUID format{};
    if(image.GetLastStatus()!=Ok||image.GetRawFormat(&format)!=Ok||
       (format!=ImageFormatPNG&&format!=ImageFormatJPEG))return false;
    if(!CompleteExternalImage(path,format==ImageFormatPNG))return false;
    if(!image.GetWidth()||!image.GetHeight()||image.GetWidth()>8192||image.GetHeight()>8192)return false;
    int w=image.GetWidth(),h=image.GetHeight();
    bool keep=size_t(w)*h*sizeof(UINT)<=maxBytes;
    if(keep){imageData.w=w;imageData.h=h;imageData.pixels.resize(size_t(w)*h);}
    else imageData.pixels.clear();
    BitmapData data{};Rect rect(0,0,w,h);
    if(image.LockBits(&rect,ImageLockModeRead,PixelFormat32bppARGB,&data)!=Ok)return false;
    if(keep)for(int y=0;y<h;++y)
        std::memcpy(imageData.pixels.data()+y*w,static_cast<BYTE*>(data.Scan0)+y*data.Stride,w*4);
    return image.UnlockBits(&data)==Ok;
}

// Orthographic thumbnail generated once on import, outside the game process.
inline bool RenderExternalCard(const GakuActors::ExternalRig& rig,const PreviewTextures& textures,
                               const std::filesystem::path& file,bool portrait,int mask=1,
                               const std::vector<int>* slots=nullptr,int pick=0){
    using namespace Gdiplus;
    if(!StartExternalGdi())return false;
    using Slot=GakuActors::ExternalPart::Attachment;
    auto visible=[&](const auto& part){
        return part.attachment==Slot::None || (mask&(part.attachment==Slot::Wings?1:2))!=0;
    };
    // The fitter has already converted model X into carrier coordinates.
    // Restore the PMX front view for cards without changing runtime vertices.
    const bool pmx=rig.profile=="PMX";
    const float screenX=pmx?float(rig.x):1.f;
    float low=1e5f,high=-1e5f,extent=0;
    for(auto& part:rig.parts)if(visible(part))for(auto& p:part.vertices){
        if(((slots||pmx)&&!portrait)||part.attachment!=Slot::None)extent=std::max(extent,std::abs(p[0]));
        if(!std::isfinite(p[0])||!std::isfinite(p[1])||!std::isfinite(p[2]))return false;
        low=std::min(low,p[1]);high=std::max(high,p[1]);
    }
    if(high-low<.01f)return false;
    const int portraitSize=slots?480:320;
    int w=portrait?portraitSize:512,h=portrait?portraitSize:640;
    float scale=(portrait?.92f*(slots?4.6f:3.1f):.93f)*h/(high-low);
    if(!portrait&&extent>0)scale=std::min(scale,.47f*w/extent);
    float top=portrait?h*.035f:(h-(high-low)*scale)*.5f;
    std::vector<UINT> pixels(w*h,0);
    std::vector<float> depth(w*h,-1e10f);
    size_t budget=90000000;
    // glTF/FBX section order is arbitrary. Resolve opaque depth before
    // compositing eye highlights, including legacy masks stored as gray RGB.
    auto highlight=[&](const auto& part){
        return GakuActors::EyeHighlight::classify(rig.profile,part.authoredName)==GakuActors::EyeHighlight::Layer::Highlight;
    };
    std::vector<const GakuActors::ExternalPart*> order;
    for(auto& part:rig.parts)order.push_back(&part);
    if(rig.profile=="SEKAI")std::stable_partition(order.begin(),order.end(),[&](auto* p){return !highlight(*p);});
    for(auto* p:order){
        const auto& part=*p;
        if(!visible(part))continue;
        if(slots){
            const int slot=slots->at(&part-rig.parts.data());
            if(slot&&!(pick&slot))continue;
        }
        PreviewTexture local;
        auto cached=textures.find(part.texture);
        if(cached==textures.end()&&!part.texture.empty()&&!ReadExternalTexture(part.texture,local))return false;
        const auto& texture=cached==textures.end()?local:cached->second;
        int tw=texture.w,th=texture.h;
        const auto& colors=texture.pixels;
        const bool glint=highlight(part);
        const bool maskRGB=glint&&GakuActors::EyeHighlight::intensityMask(
            reinterpret_cast<const unsigned char*>(colors.data()),colors.size());
        for(size_t i=0;i+2<part.vertices.size();i+=3){
            float x[3],y[3];
            for(int k=0;k<3;++k){
                auto& v=part.vertices[i+k];
                x[k]=w*.5f+screenX*v[0]*scale;y[k]=top+(high-v[1])*scale;
                if(!(std::abs(x[k])<1e7f&&std::abs(y[k])<1e7f))return false;
            }
            float det=(x[1]-x[0])*(y[2]-y[0])-(x[2]-x[0])*(y[1]-y[0]);
            if(std::abs(det)<1e-6f)continue;
            int left=std::max(0,int(std::min({x[0],x[1],x[2]}))),right=std::min(w-1,int(std::max({x[0],x[1],x[2]})));
            int top=std::max(0,int(std::min({y[0],y[1],y[2]}))),bottom=std::min(h-1,int(std::max({y[0],y[1],y[2]})));
            if(left>right||top>bottom)continue;
            size_t area=(bottom-top+1)*(right-left+1);if(area>budget)return false;budget-=area;
            for(int py=top;py<=bottom;++py)for(int px=left;px<=right;++px){
                float b=((px-x[0])*(y[2]-y[0])-(py-y[0])*(x[2]-x[0]))/det;
                float c=((py-y[0])*(x[1]-x[0])-(px-x[0])*(y[1]-y[0]))/det;
                float a=1-b-c;if(a<0||b<0||c<0)continue;
                auto interp=[&](const auto& v,int channel){return a*v[i][channel]+b*v[i+1][channel]+c*v[i+2][channel];};
                auto pos=py*w+px;float z=interp(part.vertices,2);if(z<depth[pos])continue;
                auto texel=[](float t,int n){return std::clamp(int((t-std::floor(t))*n),0,n-1);};
                UINT color=colors[texel(1-interp(part.uv,1),th)*tw+texel(interp(part.uv,0),tw)];
                if(maskRGB)color=((color&255)<<24)|0x00ffffff;
                unsigned alpha=color>>24;
                if(glint?!alpha:alpha<96)continue;
                float light=.78f+.22f*std::abs(interp(part.normals,2));
                UINT rgb=0xff000000;
                for(int k=0;k<3;++k){
                    int shift=16-8*k;
                    rgb|=UINT(std::clamp(((color>>shift)&255)*light*part.diffuse[k],0.f,255.f))<<shift;
                }
                pixels[pos]=glint?GakuActors::EyeHighlight::over(pixels[pos],rgb,alpha):rgb;
                depth[pos]=z;
            }
        }
    }
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    Bitmap bitmap(w,h,w*4,PixelFormat32bppARGB,reinterpret_cast<BYTE*>(pixels.data()));
    return bitmap.Save(file.c_str(),&png,nullptr)==Ok;
}
