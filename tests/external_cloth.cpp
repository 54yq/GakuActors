#include "../src/ExternalCloth.hpp"
#include <nlohmann/json.hpp>
#include <iostream>
#include <chrono>
#include <cstring>
using namespace GakuActors;
using C=ExternalCloth;
using P=C::P;
using M=C::M;
using Tri=std::array<P,3>;
bool hit(P a,P b,const Tri& f){
    auto u=C::sub(f[1],f[0]),v=C::sub(f[2],f[0]),d=C::sub(b,a),p=C::cross(d,v);
    float det=C::dot(u,p);if(std::abs(det)<1.e-10f)return false;
    auto r=C::sub(a,f[0]),q=C::cross(r,u);
    float x=C::dot(r,p)/det,y=C::dot(d,q)/det,t=C::dot(v,q)/det;
    return x>=0&&y>=0&&x+y<=1&&t>0&&t<1;
}
int intersections(C& c,const ExternalRig& rig,const RigPlan& plan,bool corrected){
    std::vector<Tri> body;
    for(auto& p:rig.parts)for(size_t i=2;i<p.triangles.size();i+=3){
        Tri tri{};bool ok=true;
        for(int j=0;j<3;j++){
            int k=p.triangles[i-2+j];auto w=p.skin[k];float leg=0;
            for(int l=0;l<4;l++)if(w.weight[l]>0&&plan.targets[w.index[l]].ends_with("UpLeg"))leg+=w.weight[l];
            if(leg<=.55f||plan.panels.count(p.vertices[k])){ok=false;break;}
            tri[j]=C::point(c.matrix(w),p.vertices[k]);
        }
        if(ok)body.push_back(tri);
    }
    int count=0;
    for(auto ids:c.faces){
        Tri f{};P lo{},hi{};
        for(int j=0;j<3;j++){
            auto i=ids[j];auto p=c.cloth[i].rest;
            f[j]=C::point(c.blend[i],corrected?C::add(p,c.offset[i]):p);
            for(int k=0;k<3;k++){
                lo[k]=j?std::min(lo[k],f[j][k]):f[j][k];hi[k]=j?std::max(hi[k],f[j][k]):f[j][k];
            }
        }
        for(auto& b:body){
            bool skip=false;
            for(int k=0;k<3;k++)
                if(std::max({b[0][k],b[1][k],b[2][k]})<lo[k]||std::min({b[0][k],b[1][k],b[2][k]})>hi[k]){skip=true;break;}
            if(skip)continue;
            bool found=false;
            for(int j=0;j<3;j++)if(hit(b[j],b[(j+1)%3],f)||hit(f[j],f[(j+1)%3],b)){found=true;break;}
            if(found){count++;break;}
        }
    }
    return count;
}
int wmain(int argc,wchar_t** argv){
    if(argc<3)return 2;
    TargetRig target;
    auto data=nlohmann::json::parse(std::ifstream(std::filesystem::path(argv[1])));
    for(auto& [k,v]:data.items())target[k].bind=v.get<M>();
    int failures=0;
    for(int n=2;n<argc;n++){
        auto rig=ReadExternalRig(argv[n]);auto plan=FitExternalRig(rig,target);
        SplitNeckSurface(rig,plan);
        C c;c.prepare(rig,plan);
        std::cout<<n-1<<" "<<rig.profile<<" "<<c.cloth.size()<<" "<<c.legs.size()<<" "<<c.faces.size();
        if(c.used.empty()){
            if(!plan.panels.empty())return 5;
            std::cout<<" no-panel"<<std::endl;continue;
        }
        auto reference=c;
        std::vector<P> baseline;
        float stretch=1;int flips=0;double ms=0;
        for(auto [angle,one,side]:std::array<std::tuple<float,bool,float>,16>{{
            {0.f,false,0.f},{.35f,false,0.f},{.7f,false,0.f},{1.f,false,0.f},{1.25f,false,0.f},
            {-.7f,false,0.f},{-1.25f,false,0.f},{-.8f,true,0.f},{-1.2f,true,0.f},{.8f,true,0.f},{1.2f,true,0.f},
            {.15f,true,.4f},{-.2f,true,.55f},{.3f,false,.32f},{-.3f,false,.32f},{0.f,false,0.f}}}){
            for(int k:c.used){
                auto& name=plan.targets.at(k);
                float a=name.ends_with("UpLeg")||name=="LeftLeg"||name=="RightLeg"?angle:0;
                if(one&&name.starts_with("Right"))a=0;
                M m{1,0,0,0,0,std::cos(a),std::sin(a),0,0,-std::sin(a),std::cos(a),0,0,0,0,1};
                float s=a?(name.starts_with("Left")?-side:side):0.f;
                m=C::compose(M{std::cos(s),std::sin(s),0,0,-std::sin(s),std::cos(s),0,0,0,0,1,0,0,0,0,1},m);
                auto pivot=c.center;
                if(s){
                    auto& bind=plan.bones[name.starts_with("Left")?c.left:c.right].bind;
                    pivot=C::inverseVector(bind,C::mul(C::col(bind,12),-1));
                }
                auto d=C::sub(pivot,C::point(m,pivot));
                for(int j=0;j<3;j++)m[12+j]=d[j];
                c.skin[k]=m;
            }
            auto start=std::chrono::steady_clock::now();
            c.solve();
            ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            reference.skin=c.skin;
            reference.solvePose<false>();
            if(c.offset.size()!=reference.offset.size()||
               (!c.offset.empty()&&std::memcmp(c.offset.data(),reference.offset.data(),c.offset.size()*sizeof(P)))||
               c.contacts!=reference.contacts||c.limited!=reference.limited||c.peak!=reference.peak){
                std::cerr<<"Cloth pass cache mismatch at model "<<n-1<<" pose "<<c.ticks<<std::endl;
                return 7;
            }
            for(auto f:c.faces){
                P a[3],b[3];
                for(int j=0;j<3;j++){
                    auto i=f[j];a[j]=c.posed[i];
                    b[j]=C::sub(C::point(c.blend[i],C::add(c.cloth[i].rest,c.offset[i])),c.origin);
                }
                auto normal=[](P* p){return C::cross(C::sub(p[1],p[0]),C::sub(p[2],p[0]));};
                if(C::dot(normal(a),normal(b))<0)++flips;
                for(int j=0;j<3;j++){
                    auto u=C::sub(a[j],a[(j+1)%3]),v=C::sub(b[j],b[(j+1)%3]);
                    stretch=std::max(stretch,std::sqrt(C::dot(v,v)/std::max(C::dot(u,u),.000025f)));
                }
            }
            if(baseline.empty())baseline=c.offset;
            else if(!angle&&baseline!=c.offset)return 3;
            for(auto v:c.offset)if(!std::isfinite(C::dot(v,v)))return 4;
            int before=intersections(c,rig,plan,false),after=intersections(c,rig,plan,true);
            std::cout<<" "<<before<<"/"<<after;
            if(after)++failures;
        }
        std::cout<<" peak="<<c.peak<<" limited="<<c.limited<<" caps="<<c.caps.size()
                 <<" stretch="<<stretch<<" flips="<<flips<<" meanMs="<<ms/c.ticks<<std::endl;
        if(flips||stretch>2.5f)++failures;
    }
    return failures?6:0;
}
