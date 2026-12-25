#include "../src/ExternalFbx.hpp"
#include "../src/Outfit.hpp"
#include "../src/NativeSkirtSkin.hpp"
#include <nlohmann/json.hpp>
#include <iostream>
#include <cmath>
#include <algorithm>
#include <set>
using namespace GakuActors;
using J=nlohmann::json;
using Pose=std::array<float,10>;
RigPoint apply(const Pose& t,const RigMatrix& m,RigPoint p){
    RigPoint a{},b{},out{};
    for(int i=0;i<3;i++)a[i]=(m[i]*p[0]+m[i+4]*p[1]+m[i+8]*p[2]+m[i+12])*t[i+7];
    for(int i=0;i<3;i++)b[i]=2*(t[3+(i+1)%3]*a[(i+2)%3]-t[3+(i+2)%3]*a[(i+1)%3]);
    for(int i=0;i<3;i++)out[i]=t[i]+a[i]+t[6]*b[i]+t[3+(i+1)%3]*b[(i+2)%3]-t[3+(i+2)%3]*b[(i+1)%3];
    return out;
}
float dist(RigPoint a,RigPoint b){
    float d=0;for(int i=0;i<3;i++)d+=(a[i]-b[i])*(a[i]-b[i]);return std::sqrt(d);
}
int wmain(int argc,wchar_t** argv){
    if(argc<4)return 2;
    TargetRig target;
    auto data=J::parse(std::ifstream(std::filesystem::path(argv[1])));
    for(auto& [k,v]:data.items())target[k].bind=v.get<RigMatrix>();
    std::ifstream in{std::filesystem::path(argv[2])};std::map<std::string,Pose> pose;
    for(std::string line;std::getline(in,line);){
        auto row=J::parse(line);Pose p{};for(int j=0;j<10;j++)p[j]=row[j+1].get<float>();
        pose[row[0].get<std::string>()]=p;
    }
    auto h=pose.at("Hips");RigPoint hip{h[0],h[1],h[2]};
    for(auto it=target.begin();it!=target.end();){
        if(!pose.count(it->first))it=target.erase(it);
        else ++it;
    }
    NativeSkirtSkin skin;
    int start=3;
    if(argc>3 && std::wstring(argv[3])==L"--skin"){
        if(argc<6)return 2;
        std::filesystem::path file(argv[4]);
        int vertices=std::stoi(file.parent_path().filename().wstring());
        if(!skin.read(file,vertices,target))throw std::runtime_error("Incompatible carrier skirt");
        start=5;
    }
    const bool skinLoaded=start==5;
    bool fixed=start<argc&&std::wstring(argv[start])==L"--fixed-hair";
    if(fixed)++start;
    int outfit=0;
    if(start<argc&&std::wstring(argv[start])==L"--outfit"){
        if(start+2>=argc)return 2;
        outfit=std::stoi(argv[start+1]);
        if(outfit<16||outfit>31)return 2;
        start+=2;
    }
    if(start>=argc)return 2;
    int errors=0;
    for(int i=start;i<argc;i++){
        auto rig=ReadExternalRig(argv[i]);
        rig.fixedHair=fixed;
        std::vector<std::vector<RigPoint>> source;
        std::vector<std::vector<bool>> panels;
        for(auto& part:rig.parts){
            auto& mask=panels.emplace_back();
            for(auto& w:part.skin){
                float cloth=0;
                for(int l=0;l<4;l++)if(w.weight[l]>0){
                    auto name=rig.bones.at(w.index[l]);
                    for(auto& c:name)c=char(std::tolower((unsigned char)c));
                    if(name.find("skirt")!=std::string::npos||name.find("apron")!=std::string::npos)
                        cloth+=w.weight[l];
                }
                mask.push_back(cloth>=.5f);
            }
        }
        for(auto& part:rig.parts)source.push_back(part.vertices);
        auto slots=outfit?Outfit::sections(rig):std::vector<int>{};
        auto plan=FitExternalRig(rig,target,skinLoaded?&skin:nullptr);
        if(outfit){
            Outfit::retain(rig,plan,outfit,slots);
            Outfit::supportPanels(rig,plan,target);
            for(size_t k=slots.size();k-->0;)if(!(slots[k]&outfit)){
                source.erase(source.begin()+k);
                panels.erase(panels.begin()+k);
            }
        }
        struct Corner {RigPoint point;std::string mesh,bone;};
        std::map<std::array<int,3>,Corner> seams;
        float gap=0,clearance=10;
        size_t samples=0,inside=0;
        J seam,closest;
        float fingerGrowth=0,maxEdge=0,maxRange=0,minY=100,maxY=-100;
        size_t bad=0,total=0; J worst;
        std::map<std::string,float> growthByRegion;
        J extremes;
        std::map<std::string,size_t> active;
        float restMin=100,restMax=-100,weightError=0;
        std::map<std::string,float> nearest;
        std::set<std::string> morphs;
        for(auto& part:rig.parts){
            if(part.normals.size()!=part.vertices.size())throw std::runtime_error("Normal count mismatch");
            for(auto& n:part.normals){
                float len=dist(n,RigPoint{});
                if(!std::isfinite(len)||std::abs(len-1.f)>.01f)throw std::runtime_error("Invalid normal in "+part.meshName);
            }
            std::vector<RigPoint> posed;
            for(auto& m:part.morphs)morphs.insert(m.name);
            for(size_t j=0;j<part.vertices.size();j++){
                RigPoint out{};auto w=part.skin[j];
                restMin=std::min(restMin,part.vertices[j][1]);
                restMax=std::max(restMax,part.vertices[j][1]);
                float sum=0;
                for(int k=0;k<4;k++)if(w.weight[k]>0){
                    int id=w.index[k];auto& key=plan.targets.at(id);
                    sum+=w.weight[k];active[key]++;
                    auto r=apply(pose.at(key),target.at(key).bind,part.vertices[j]);
                    for(int c=0;c<3;c++)out[c]+=r[c]*w.weight[k];
                }
                weightError=std::max(weightError,std::abs(sum-1.f));
                auto src=source.at(&part-rig.parts.data()).at(j);
                auto key=plan.targets.at(w.index[0]);
                if(key.find("Arm")!=std::string::npos||key.find("Hand")!=std::string::npos||
                   key.find("Shoulder")!=std::string::npos){
                    std::array<int,3> loc{};
                    for(int c=0;c<3;c++)loc[c]=int(std::round(src[c]*10000));
                    auto [it,fresh]=seams.try_emplace(loc,Corner{out,part.meshName,key});
                    auto& v=it->second;
                    if(!fresh&&dist(out,v.point)>gap){
                        gap=dist(out,v.point);
                        seam={v.mesh,v.bone,part.meshName,key,part.vertices[j]};
                    }
                }
                if(panels.at(&part-rig.parts.data()).at(j)||key.find("Skirt")!=std::string::npos){
                    for(std::string side:{"Left","Right"}){
                        auto a=pose.at(side+"UpLeg"),b=pose.at(side+"Leg");
                        float dot=0,n=0;
                        for(int c=0;c<3;c++){dot+=(out[c]-a[c])*(b[c]-a[c]);n+=(b[c]-a[c])*(b[c]-a[c]);}
                        if(n<.001f||dot<.15f*n||dot>n)continue;
                        RigPoint q{};
                        for(int c=0;c<3;c++)q[c]=a[c]+dot/n*(b[c]-a[c]);
                        auto r=dist(out,q);samples++;if(r<.04f)inside++;
                        if(r<clearance){clearance=r;closest={key,part.vertices[j],side,part.meshName,dot/n};}
                    }
                }
                posed.push_back(out);float range=dist(out,hip);
                if(!std::isfinite(range)||range>1.6f)bad++;
                total++;maxRange=std::max(maxRange,range);minY=std::min(minY,out[1]);maxY=std::max(maxY,out[1]);
                for(auto key:{"Head","LeftHand","RightHand","LeftFoot","RightFoot"}){
                    auto t=pose.at(key);float d=dist(out,{t[0],t[1],t[2]});
                    if(!nearest.count(key)||nearest[key]>d)nearest[key]=d;
                }
            }
            for(size_t t=0;t<posed.size();t+=3)for(int k=0;k<3;k++){
                auto a=t+k,b=t+(k+1)%3;
                float growth=dist(posed[a],posed[b])-dist(part.vertices[a],part.vertices[b]);
                bool panel=false;
                for(auto vertex:{a,b})for(int q=0;q<4;++q)if(part.skin[vertex].weight[q]>.01f)
                    panel|=plan.targets.at(part.skin[vertex].index[q]).find("Skirt")!=std::string::npos;
                for(auto vertex:{a,b})for(int q=0;q<4;++q)if(part.skin[vertex].weight[q]>.01f){
                    auto& name=plan.targets.at(part.skin[vertex].index[q]);
                    for(auto label:{"Hair","Ribbon","Cloth","Sleeve","Hand","ForeArm","Arm","Shoulder","Leg","Foot","Toe","Neck","Skirt"}){
                        if(name.find(label)==std::string::npos)continue;
                        if(std::string_view(label)=="Leg")
                            growthByRegion[panel?"LegPanel":"LegBody"]=std::max(growthByRegion[panel?"LegPanel":"LegBody"],growth);
                        if(growth>growthByRegion[label]){
                            growthByRegion[label]=growth;
                            auto& record=extremes[label];
                            record={{"mesh",part.meshName},{"a",part.vertices[a]},{"b",part.vertices[b]}};
                            for(auto v:{a,b})for(int l=0;l<4;++l)if(part.skin[v].weight[l]>0)
                                record[v==a?"from":"to"][plan.targets.at(part.skin[v].index[l])]=part.skin[v].weight[l];
                        }
                        break;
                    }
                }
                for(int j=0;j<4;j++)if(part.skin[a].weight[j]>0 &&
                    plan.targets[part.skin[a].index[j]].find("Hand")!=std::string::npos)
                    fingerGrowth=std::max(fingerGrowth,growth);
                if(growth>maxEdge){
                    maxEdge=growth;
                    worst={{"mesh",part.meshName},{"corners",{a,b}}};
                    for(auto c:{a,b})for(int q=0;q<4;q++)if(part.skin[c].weight[q]>0)
                        worst["weights"][std::to_string(c)][plan.targets.at(part.skin[c].index[q])]=part.skin[c].weight[q];
                }
            }
        }
        J result={{"profile",rig.profile},{"corners",total},{"bad",bad},{"maxRange",maxRange},{"worldY",{minY,maxY}},{"maxEdgeGrowth",maxEdge},{"handEdgeGrowth",fingerGrowth},{"worst",worst},{"near",nearest},{"morphs",morphs}};
        result["regions"]=growthByRegion;
        result["armSeam"]={gap,seam};
        result["skirtAxis"]={samples,inside,clearance};
        result["closest"]=closest;
        result["extremes"]=extremes;
        result["restY"]={restMin,restMax};
        result["weightError"]=weightError;
        result["active"]=active;
        if(weightError>.0001f)errors++;
        std::cout<<result.dump()<<std::endl;
        if(bad||minY<h[1]-1.4f||maxY>h[1]+1.4f)errors++;
    }
    return errors;
}
