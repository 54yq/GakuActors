#pragma once
#include "ExternalLiveSurface.hpp"
namespace GakuActors {
// Source-space hair reflection. Interpolate the mesh inputs once, then
// evaluate camera rays at runtime. No lighting is stored in the sidecar.
struct HairField {
    // Mirrors live_hair.hair_slot. Keep FBX parts and skinning independent,
    // and look up their original UV/position in the shared GLH1 table.
    static std::string scspSlot(const std::string& mesh){
        auto name=FaceKey(mesh);
        if(name.starts_with("hairdetail_"))return "backhair";
        auto end=name.find_last_not_of("0123456789");
        if(end!=name.npos&&end+1<name.size()){
            if(name[end]!='_'&&name[end]!='-')++end;
            name.resize(end);
        }
        if(name=="backlonghair"||name=="innerhair"||name=="hair_backhead"||name=="hair_pony")return "backhair";
        if(name=="hair_frontside")return "sidehair";
        if(name=="fronthair"||name=="sidehair"||name=="backhair")return name;
        return {};
    }
    using Pixel=std::array<unsigned char,4>;
    struct Sample {int pixel; RigPoint p; float noise,mask;};
    std::vector<Sample> samples;
    std::vector<Pixel> albedo;
    std::vector<unsigned char> cube,noise,area;
    using Vertex=std::array<float,7>;
    std::map<std::string,std::vector<Vertex>> source;
    std::map<const ExternalPart*,std::vector<EyeUV>> strandUV;
    RigPoint fittedCenter{};
    float fittedScale{1},fitError{};
    std::string profile;
    int width{},height{},matched{},missing{};
    float radius{},scale{},bias{};
    RigPoint center{};
    static float dot(RigPoint a,RigPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
    static RigPoint unit(RigPoint v){
        float k=1/std::sqrt(std::max(1.e-12f,dot(v,v)));
        for(float& c:v)c*=k;
        return v;
    }
    void load(const std::filesystem::path& path,const std::string& game){
        std::ifstream f(path,std::ios::binary);
        f.exceptions(std::ios::failbit|std::ios::badbit);
        auto read=[&](void* data,size_t size){f.read(static_cast<char*>(data),size);};
        char tag[8];read(tag,8);
        if(std::string(tag,8)!="GLH1"+game+(game=="UMA"?" ":""))throw std::runtime_error("Hair profile mismatch");
        profile=game;
        if(game=="SCSP"){
            read(&radius,4);read(&scale,4);read(&bias,4);read(center.data(),12);
            if(!(radius>.02f&&radius<.4f&&std::abs(scale)<4&&std::abs(bias)<4&&dot(center,center)<16))
                throw std::runtime_error("Invalid reflection sphere");
            cube.resize(6*128*128);read(cube.data(),cube.size());
            noise.resize(65536);read(noise.data(),noise.size());
        }
        area.resize(65536);read(area.data(),area.size());
        if(game=="SCSP")for(auto name:{"fronthair","sidehair","backhair"}){
            uint32_t count=0;read(&count,4);
            if(count>60000)throw std::runtime_error("Hair source too large");
            auto& table=source[name];table.resize(count);read(table.data(),count*sizeof(Vertex));
            for(auto& v:table)for(float x:v)if(!(std::abs(x)<16))throw std::runtime_error("Invalid source vertex");
        }
    }
    static float lookup(const unsigned char* map,int n,float u,float v){
        float x=std::clamp(u*(n-1),0.f,float(n-1)),y=std::clamp(v*(n-1),0.f,float(n-1));
        int i=std::min(int(x),n-2),j=std::min(int(y),n-2);
        auto a=map+i+j*n;
        return std::lerp(std::lerp(float(a[0]),float(a[1]),x-i),
                         std::lerp(float(a[n]),float(a[n+1]),x-i),y-j)/255.f;
    }
    float ring(float x,float y,float z)const{
        float a=std::abs(x),b=std::abs(y),c=std::abs(z);
        int side;float u,v,m;
        if(a>=b&&a>=c){side=x>=0?0:1;u=x>=0?-z:z;v=-y;m=a;}
        else if(b>=c){side=y>=0?2:3;u=x;v=y>=0?z:-z;m=b;}
        else{side=z>=0?4:5;u=z>=0?x:-x;v=-y;m=c;}
        if(m<1.e-6f)return 0;
        return lookup(cube.data()+side*16384,128,.5f+.5f*u/m,.5f+.5f*v/m);
    }
    void prepare(const ExternalRig& rig,const ExternalPart& part,int w,int h,bool gpu=false){
        if(w<=0||h<=0||int64_t(w)*h>4194304)throw std::runtime_error("Hair texture size");
        width=w;height=h;
        std::vector<int> pixels(w*h,-1);
        size_t budget=32000000;
        // Least-squares similarity with the source axes already aligned.
        // A fixed radius drifts when the importer's unit scale changes.
        std::array<double,3> raw{},fit{};
        double rr=0,ff=0,rf=0;
        size_t count=0;
        for(auto& mesh:rig.parts){
            auto name=FaceKey(mesh.meshName);
            if(mesh.texture!=part.texture||name.find("hair")==std::string::npos)continue;
            std::vector<Vertex> vertices;
            std::multimap<std::pair<int,int>,const Vertex*> byUV;
            auto key=[](float x){return int(std::round(x*8192));};
            if(profile=="SCSP")for(auto& v:source[scspSlot(mesh.meshName)])byUV.emplace(std::make_pair(key(v[0]),key(v[1])),&v);
            for(size_t i=0;i<mesh.uv.size();++i){
                auto uv=mesh.uv[i];auto p=mesh.vertices[i];
                if(!(std::abs(uv[0])<16&&std::abs(uv[1])<16))throw std::runtime_error("UV range");
                Vertex v{uv[0]*w-.5f,uv[1]*h-.5f,uv[0],uv[1],mesh.normals[i][0],mesh.normals[i][1],mesh.normals[i][2]};
                if(profile=="SCSP"){
                    auto it=byUV.lower_bound({key(uv[0])-1,-200000});
                    auto end=byUV.upper_bound({key(uv[0])+1,200000});
                    float best=1000;
                    for(;it!=end;++it){
                        auto& a=*it->second;
                        if(std::abs(uv[0]-a[0])>.00001f||std::abs(uv[1]-a[1])>.00001f)continue;
                        float dx=p[0]-a[4],dy=p[1]-a[5],dz=p[2]-a[6];
                        float d=dx*dx+dy*dy+dz*dz;
                        if(d>=best)continue;
                        best=d;v[2]=a[2];v[3]=a[3];
                        for(int j=0;j<3;j++)v[j+4]=a[j+4]-center[j];
                    }
                    if(best==1000){++missing;v[2]=-10;}else ++matched;
                    if(gpu){
                        if(best==1000)throw std::runtime_error("Unmapped reflection UV");
                        strandUV[&mesh].push_back({v[2],v[3]});
                        for(int j=0;j<3;++j){
                            double x=v[4+j],y=p[j];
                            raw[j]+=x;fit[j]+=y;
                            rr+=x*x;ff+=y*y;rf+=x*y;
                        }
                        ++count;
                    }
                }
                vertices.push_back(v);
            }
            if(gpu)continue;
            for(size_t t=0;t<mesh.triangles.size();t+=3){
                auto& a=vertices.at(mesh.triangles[t]);auto& b=vertices.at(mesh.triangles[t+1]);auto& c=vertices.at(mesh.triangles[t+2]);
                if(std::min({a[2],b[2],c[2]})<=-10)continue;
                float u=b[0]-a[0],v=b[1]-a[1],r=c[0]-a[0],s=c[1]-a[1],det=u*s-v*r;
                if(std::abs(det)<1.e-6f)continue;
                int right=std::min(w-1,int(std::max({a[0],b[0],c[0]})));
                int top=std::min(h-1,int(std::max({a[1],b[1],c[1]})));
                for(int y=std::max(0,int(std::min({a[1],b[1],c[1]})));y<=top;y++)
                for(int x=std::max(0,int(std::min({a[0],b[0],c[0]})));x<=right;x++){
                    if(!budget--)throw std::runtime_error("Hair UV coverage budget");
                    float l=((x-a[0])*s-(y-a[1])*r)/det,k=((y-a[1])*u-(x-a[0])*v)/det;
                    if(l<0||k<0||l+k>1)continue;
                    auto f=[&](int j){return a[j]+l*(b[j]-a[j])+k*(c[j]-a[j]);};
                    auto i=y*w+x;
                    if(pixels[i]>=0)continue;
                    float m=profile=="MLTD"?1.f:lookup(area.data(),256,f(2),f(3));
                    if(m<.002f)continue;
                    RigPoint p{f(4),f(5),f(6)};
                    if(profile!="SCSP")p=unit(p);
                    float factor=noise.empty()?1.f:bias+scale*lookup(noise.data(),256,f(2),f(3));
                    pixels[i]=int(samples.size());samples.push_back({i,p,factor,m});
                }
            }
        }
        if(gpu&&profile=="SCSP"){
            if(!count)throw std::runtime_error("Missing reflection sphere");
            for(int j=0;j<3;++j){
                rr-=raw[j]*raw[j]/count;
                ff-=fit[j]*fit[j]/count;
                rf-=raw[j]*fit[j]/count;
            }
            if(!(rr>1.e-8&&rf>0&&std::isfinite(ff)))throw std::runtime_error("Degenerate hair fit");
            fittedScale=float(rf/rr);
            fitError=float(std::sqrt(std::max(0.,ff-rf*rf/rr)/count));
            if(!(fittedScale>.25f&&fittedScale<4.f&&fitError<radius*fittedScale*.1f))
                throw std::runtime_error("Inconsistent source hairstyle");
            for(int j=0;j<3;++j)fittedCenter[j]=float((fit[j]-fittedScale*raw[j])/count);
        }
        if(!gpu&&(samples.empty()||missing>matched/20))throw std::runtime_error("Unmatched hair surface");
        source.clear();
    }
    void render(RigPoint view,Pixel* output,float gain)const{
        bool sc=profile=="SCSP",ml=profile=="MLTD";
        for(auto& sample:samples){
            auto p=sample.p;float spec;
            if(sc){
                float d=std::max(0.f,dot(p,view));
                for(int j=0;j<3;j++)p[j]-=view[j]*d;
                float t=std::sqrt(std::max(0.f,radius*radius-dot(p,p)));
                spec=ring((p[0]+view[0]*t)*sample.noise,p[1]+view[1]*t,(p[2]+view[2]*t)*sample.noise);
            }else{
                float d=2*std::max(0.f,dot(p,view));
                for(int j=0;j<3;j++)p[j]=d*p[j]-view[j];
                if(ml)spec=lookup(area.data(),256,.5f+.5f*p[0],.5f+.5f*p[1]);
                else{float h=std::max(0.f,.15f*p[0]+.76f*p[1]+.63f*p[2]);h*=h;h*=h;spec=h*h;}
            }
            auto& src=albedo[sample.pixel];auto& dst=output[sample.pixel];
            float weight=std::clamp(gain*sample.mask*spec,0.f,.75f);
            for(int j=0;j<3;j++)dst[j]=static_cast<unsigned char>(src[j]+(255-src[j])*weight+.5f);
        }
    }
};
}
