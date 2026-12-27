#include "../src/ExternalFbx.hpp"
#include "../src/ExternalSekaiFace.hpp"
#include "../src/NativeSkirtSkin.hpp"
#include "../src/ExternalHair.hpp"
#include <nlohmann/json.hpp>
#include <iostream>
#include <cmath>
#include <cctype>
#include <set>
using namespace GakuActors;
// A hand can have a high web. Beyond half the proximal phalanx require
// an actual short edge to the same adjacent root, not just close fingers.
static bool supportedWeb(const ExternalRig& rig,const RigPlan& plan,const RigPoint& point,
                         const std::string& key,const std::string& other){
    if(key.back()!='1'||other.back()!='1')return false;
    bool adjacent=false;
    for(std::string hand:{"LeftHand","RightHand"}){
        int first=-1,second=-1,i=0;
        for(std::string digit:{"Index","Middle","Ring","Pinky"}){
            if(key==hand+digit+"1")first=i;
            if(other==hand+digit+"1")second=i;
            ++i;
        }
        if(first>=0&&second>=0&&std::abs(first-second)==1)adjacent=true;
    }
    if(!adjacent)return false;
    auto distance=[](RigPoint a,RigPoint b){
        return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
    };
    for(const auto& p:rig.parts){
        if(p.attachment!=ExternalPart::Attachment::None||p.skin.empty())continue;
        for(size_t j=2;j<p.triangles.size();j+=3){
            for(int k=0;k<3;++k){
                auto a=p.triangles[j-2+k];
                if(plan.targets.at(p.skin.at(a).index[0])!=key||distance(point,p.vertices[a])>.012f)continue;
                for(int t=1;t<=2;++t){
                    auto b=p.triangles[j-2+(k+t)%3];
                    if(plan.targets.at(p.skin.at(b).index[0])==other&&
                       distance(p.vertices[a],p.vertices[b])<.00455f)return true;
                }
            }
        }
    }
    return false;
}
// Expanded profiles have a direct target per native channel. SEKAI keeps
// five authored vowels shared by all opening tracks and distinct closed
// poses. Drive their actual runtime mixer, including explicit closure.
struct SpeechReplay {
    std::map<std::string,int> direct;
    PmxSpeech speech;
    explicit SpeechReplay(const ExternalRig& rig){
        if(rig.profile!="SEKAI")return;
        std::map<std::string,int> channels;
        for(int i=1;i<=33;++i)channels.emplace(NumberedRole("mouth",i),i);
        speech.bind(rig,channels);
        for(auto& p:rig.parts)for(auto& m:p.morphs){
            auto it=channels.find(FaceKey(m.name));
            if(it!=channels.end())direct.insert(*it);
        }
        for(int i:{24,25,21,27,23}){
            auto name=NumberedRole("mouth",i);
            if(!direct.contains(name)||!speech.targets.contains(name)||
               !(speech.measured[i]>1.f&&speech.measured[i]<=45.f))
                throw std::runtime_error("Missing measured vowel "+name);
        }
        for(int i=1;i<=33;++i){
            const auto& spec=native_lips::lips[i];
            const auto name=NumberedRole("mouth",i);
            LipTransition::Weights source{};
            source[i]=100;
            auto pose=sample(source);
            LimitFaceGroups(pose,true);
            float opening=0;
            for(const auto& [key,value]:pose){
                if(!(value>=0.f&&value<=100.f))throw std::runtime_error("Invalid speech weight "+name);
                opening+=speech.measured.at(LipTransition::role(key))*value*.01f;
            }
            if(spec.gap>0){
                if(!(opening>.01f&&opening<=45.f))throw std::runtime_error("Missing speech opening "+name);
            }else{
                if(!(std::abs(opening)<.01f))throw std::runtime_error("Unsealed closed pose "+name);
                if((spec.width||spec.corner)&&(!direct.contains(name)||pose.at(name)!=100.f))
                    throw std::runtime_error("Missing closed speech shape "+name);
            }
        }
        SekaiFace::Look look;
        if(!look.fit(rig))throw std::runtime_error("Missing gaze profile");
    }
    std::map<std::string,float> sample(const LipTransition::Weights& source)const{
        std::map<std::string,float> keys;
        if(direct.empty()){
            for(int i=1;i<=33;++i)keys[NumberedRole("mouth",i)]=source[i];
        }else{
            for(auto& [name,index]:direct)keys[name]=source.at(index);
            speech.update(keys,[&](int n){return source.at(n);});
        }
        return keys;
    }
};
static void replayLips(const ExternalRig& surface,const nlohmann::json& clips,const SpeechReplay& speech){
    int frames=0,raw=0,filtered=0,closed=0,missed=0;
    for(auto& clip:clips){
        LipTransition lip;
        if(!lip.fit(surface))throw std::runtime_error("Missing lip fit");
        lip.spanMs=60;
        int last=-1,run=0;
        float a=0,b=0,x=0,y=0;
        auto spike=[](float u,float v,float w){return (v-u)*(v-w)>0&&std::min(std::abs(v-u),std::abs(v-w))>5.f;};
        for(auto& row:clip.at("trace")){
            int tick=row.at(0);
            if(last+1!=tick){run=0;lip.initialized=false;lip.hadChannels=false;}
            last=tick;
            LipTransition::Weights source{};
            for(size_t j=4;j<row.size();j+=2){
                int n=row.at(j).get<int>();
                if(n<1||n>33)throw std::runtime_error("Invalid replay channel");
                source.at(n)=row.at(j+1).get<float>()*.01f;
            }
            auto keys=speech.sample(source);
            LimitFaceGroups(keys,true);
            lip.constrain(keys);
            lip.update(keys,run?row.at(1).get<float>()*.01f:0.f);
            if(run>=2){raw+=spike(a,b,lip.before);filtered+=spike(x,y,lip.after);}
            if(row.size()==6&&row[4]==2&&row[5]==10000){
                ++closed;missed+=std::abs(lip.after)>.01f;
            }
            a=b;b=lip.before;x=y;y=lip.after;++run;++frames;
        }
    }
    std::cout<<"replay="<<frames<<" spikes="<<raw<<"->"<<filtered<<" closed="<<closed<<" missed="<<missed<<" ";
    if(!raw||!closed||filtered||missed)throw std::runtime_error("Lip replay failed");
}
static void testNeckWedge(){
    RigPlan plan;plan.targets={"Spine2","Neck"};
    ExternalPart p;p.meshName="BodySkin";
    p.vertices={{-.002f,1.29f,0},{.002f,1.29f,0},{0,1.32f,.005f},
                {-.009f,1.32f,.005f},{.009f,1.32f,.005f},{0,1.26f,0}};
    p.uv={{.1f,.1f},{.12f,.1f},{.11f,.2f},{0,.2f},{.2f,.2f},{.11f,0}};
    p.skin.assign(6,RigWeight{{.8f,.2f},{1,0}});
    p.skin[0]=p.skin[1]=RigWeight{{.75f,.25f},{0,1}};
    p.skin[5]={{1},{0}};
    p.normals.assign(6,{0,0,1});
    p.triangles={0,1,2,0,2,3,2,1,4,1,0,5};
    auto check=[&](const ExternalPart& part,size_t expected){
        ExternalRig rig;rig.parts.push_back(part);
        SplitNeckSurface(rig,plan);
        size_t neck=0,total=0;
        for(auto& q:rig.parts){
            if(q.neckSurface)neck+=q.triangles.size();
            total+=q.triangles.size();
        }
        if(total!=part.triangles.size()||neck!=expected)throw std::runtime_error("Incorrect lower neck split");
    };
    check(p,9);
    auto one=p;one.triangles.resize(6);check(one,3);
    auto wide=p;wide.vertices[0][0]=-.015f;check(wide,6);
    auto mixed=p;mixed.meshName="M_Body";check(mixed,6);
    // An adjacent edge in position only can belong to another UV island.
    auto other=p;
    other.vertices.push_back(p.vertices[2]);other.normals.push_back(p.normals[2]);
    other.skin.push_back(p.skin[2]);other.uv.push_back({.51f,.8f});
    other.triangles[6]=6;check(other,6);
}

static void testScleraWeights(){
    const std::vector<std::string> bones={"Head","Eye_up_01_R","Eye_middle_01_R","Eye_bottom_R"};
    ExternalPart part;
    part.meshName="M_Head";
    auto add=[&](float x,float y,int third,float height){
        int base=int(part.vertices.size());
        part.vertices.insert(part.vertices.end(),{{x,y,0},{x+.018f,y,0},{x,y+.01f,0}});
        part.uv.insert(part.uv.end(),{{0,0},{.1f,0},{0,height}});
        for(int bone:{0,1,third}){
            part.skin.push_back(RigWeight{{1},{bone}});
            part.triangles.push_back(base++);
        }
    };
    auto check=[&](std::initializer_list<int> expected){
        auto roles=EyeIslands(part,bones);
        std::vector<int> want;
        for(int role:expected)want.insert(want.end(),3,role);
        if(roles!=want)throw std::runtime_error("Sclera or lash classification");
    };
    add(.02f,0,2,.08f);
    check({});
    add(-.04f,0,2,.08f);
    add(.02f,.02f,2,.01f);
    add(-.04f,.02f,2,.01f);
    check({1,1,0,0});
    add(.02f,.04f,3,.08f);
    add(-.04f,.04f,3,.08f);
    check({0,0,0,0,1,1});
    // Bilateral M_Face whites weighted entirely to the eyelids. A broad
    // lash, a single island or a different atlas must not trigger this.
    part={};part.meshName="M_Face";
    const std::vector<std::string> lids={"Eye_bottom_01_L","Eye_up_01_L","Eye_middle_01_L","Eyelashes_L"};
    add(.02f,0,2,.08f);
    if(!EyeIslands(part,lids).empty())throw std::runtime_error("Unpaired sclera");
    add(-.04f,0,2,.08f);
    if(EyeIslands(part,lids)!=std::vector<int>(6,1))throw std::runtime_error("Missing lid-only whites");
    auto both=part;
    part.uv.back()[1]+=.02f;
    if(!EyeIslands(part,lids).empty())throw std::runtime_error("Mismatched sclera atlas");
    part=both;
    part.skin[1]={{.5f,.5f},{1,3}};
    if(!EyeIslands(part,lids).empty())throw std::runtime_error("Lash became a white");
    part=both;
    add(.02f,.02f,2,.08f);
    if(!EyeIslands(part,lids).empty())throw std::runtime_error("Ambiguous lid-only white");
}

int wmain(int argc,wchar_t** argv){
    if(argc<3)return 2;
    testNeckWedge();
    testScleraWeights();
    ExternalPart probe;
    probe.neckSurface=true;
    probe.vertices={{0,-.025f,.015f},{0,-.001f,.015f},{0,.010f,.018f},{0,.010f,-.018f}};
    probe.normals={{0,0,1},{0,0,1},{0,0,1},{0,0,-1}};
    std::vector<RigPoint> fitted;
    if(FitThroat(probe,0,1,fitted,true)!=2||fitted[0]!=probe.normals[0]||fitted[3]!=probe.normals[3]||
       std::abs(fitted[1][1]+.16f)>.001f||std::abs(fitted[2][1]+.98f)>.001f)return 10;
    RigMatrix rot{0,1,0,0,-1,0,0,0,0,0,1,0,4,2,1,1};
    RigMatrix inv{0,-1,0,0,1,0,0,0,0,0,1,0,-2,4,-1,1};
    RigMatrix bind{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    RigPoint point{.04f,1.45f,.06f};
    auto still=IrisDisplacement(inv,bind,rot,bind,point);
    if(std::abs(still[0])+std::abs(still[1])>1.e-6f)return 7;
    rot[13]+=.002f;
    auto move=IrisDisplacement(inv,bind,rot,bind,point);
    if(std::abs(move[0]-.002f)>1.e-6f||std::abs(move[1])>1.e-6f)return 8;
    std::map<std::string,float> mix{{"mouth_015",64.f},{"mouth_028",100.f},{"eye_004",100.f},{"eye_005",100.f}};
    auto legacy=mix;
    LimitFaceGroups(legacy,false);
    if(legacy["eye_004"]!=50||legacy["mouth_015"]>=40)return 4;
    LimitFaceGroups(mix,true);
    if(mix["mouth_015"]!=64||mix["eye_004"]!=100||mix["eye_005"]!=100)return 5;
    mix["eye_001"]=35;mix["mouth_024"]=64;
    LimitFaceGroups(mix,true);
    if(mix["eye_005"]!=65||mix["mouth_024"]!=50||mix["mouth_028"]!=100)return 6;
    TargetRig target;
    auto input=nlohmann::json::parse(std::ifstream(std::filesystem::path(argv[1])));
    for(auto& [name,m]:input.items())target[name].bind=m.get<RigMatrix>();
    int failures=0;
    bool replay=argc>=5&&std::wstring(argv[2])==L"--replay";
    nlohmann::json clips;
    if(replay)clips=nlohmann::json::parse(std::ifstream(std::filesystem::path(argv[3])));
    NativeSkirtSkin carrier;
    const bool native=std::wstring(argv[2])==L"--native-skirt";
    if(native&&(argc<6||!carrier.read(argv[3],std::stoi(argv[4]),target)))return 9;
    for(int i=native?5:replay?4:2;i<argc;i++){
        try{
            auto rig=ReadExternalRig(argv[i]);
            auto lashes=RestoreLashBand(rig);
            if(rig.profile=="CGSS"||rig.profile=="UMA"){
                auto copy=rig;
                auto roles=EyeMasks(copy);
                if(roles.empty())throw std::runtime_error("Missing eye mask pair");
                size_t before=0,after=0;
                for(auto& p:copy.parts)before+=p.triangles.size();
                for(size_t j=0;j<roles.size();++j){
                    auto& r=roles[j];
                    for(size_t k=0;k<r.size();k+=3)
                        if(r[k]!=r.at(k+1)||r[k]!=r.at(k+2))throw std::runtime_error("Split eye triangle");
                    SplitEyeIslands(copy,j,r);
                }
                for(auto& p:copy.parts){
                    after+=p.triangles.size();
                    for(auto& m:p.morphs)if(m.delta.size()!=p.vertices.size())
                        throw std::runtime_error("Eye morph truncated");
                }
                if(before!=after)throw std::runtime_error("Eye triangle loss");
                if(copy.profile=="UMA"){
                    bool available=false;
                    for(auto& p:copy.parts)if(p.meshName=="ExternalIris"){
                        auto path=p.texture.stem().string();
                        if(path.ends_with("_eye0"))available=std::filesystem::exists(
                            p.texture.parent_path()/(path.substr(0,path.size()-1)+"hi.png"));
                    }
                    auto count=AddEyeReflections(copy);
                    if(count!=size_t(available))throw std::runtime_error("Eye reflection resource");
                    if(count){
                        const auto& layer=copy.parts.back();
                        int sides=0;
                        for(size_t k=0;k<layer.uv.size();++k){
                            auto uv=layer.uv[k];
                            if(uv[0]>.2f&&uv[0]<.8f&&uv[1]>.2f&&uv[1]<.8f)
                                sides|=layer.vertices[k][0]>0?1:2;
                        }
                        if(sides!=3)throw std::runtime_error("Eye highlight atlas mapping");
                        std::cout<<"sourceHighlight="<<layer.vertices.size()<<" ";
                    }
                }
                auto incomplete=rig;
                for(auto& name:incomplete.bones)if(FaceKey(name)=="eye_l")name="Head";
                if(!EyeMasks(incomplete).empty())throw std::runtime_error("Partial eye mask");
                for(auto& p:copy.parts)if(p.meshName.starts_with("External"))
                    std::cout<<p.meshName<<"="<<p.vertices.size()<<" ";
            }
            if(rig.profile!="UMA"&&lashes)throw std::runtime_error("Unexpected lash correction");
            std::cout<<"lashCorners="<<lashes<<" ";
            std::vector<std::vector<float>> masks;
            for(auto& p:rig.parts){
                auto& mask=masks.emplace_back();
                for(auto& w:p.skin){
                    float sum=0;
                    for(int j=0;j<4;j++)if(w.weight[j]>0){
                        auto bone=FaceKey(rig.bones.at(w.index[j]));
                        if(bone=="eye_l"||bone=="eye_r")sum+=w.weight[j];
                    }
                    mask.push_back(sum);
                }
            }
            auto reversed=rig;
            for(auto& part:reversed.parts)for(auto& v:part.normals)for(auto& c:v)c=-c;
            std::set<std::string> weightedChains;
            for(auto& part:rig.parts)for(auto& w:part.skin)for(int j=0;j<4;j++){
                if(w.weight[j]<=0)continue;
                auto name=rig.bones.at(w.index[j]);
                auto lower=name;
                for(auto& c:lower)c=char(std::tolower((unsigned char)c));
                if(lower.find("hair")!=std::string::npos||lower.find("skirt")!=std::string::npos)
                    weightedChains.insert(name);
            }
            {
                auto fixed=rig;
                fixed.fixedHair=true;
                auto pinned=FitExternalRig(fixed,target,native?&carrier:nullptr);
                for(auto& [name,count]:pinned.weightedTargets)
                    if(count&&name.find("Hair")!=name.npos)
                        throw std::runtime_error("Fixed hair still driven by "+name);
            }
            auto plan=FitExternalRig(rig,target,native?&carrier:nullptr);
            if(rig.profile=="MLTD")for(const auto& b:plan.bindings){
                for(std::string side:{"Left","Right"}){
                    std::string lr=side=="Left"?"_L":"_R";
                    if(b.source=="MOMO_RT"+lr+"__twist_x0"||b.source=="MOMO_MD"+lr+"__twist_x50"){
                        bool roll=b.source.starts_with("MOMO_MD")&&target.count(side+"UpLeg_Roll_H");
                        if(b.target!=side+(roll?"UpLeg_Roll_H":"UpLeg")||b.method!="alias")
                            throw std::runtime_error("Thigh twist crossed knee: "+b.source);
                    }
                }
            }
            // A lateral T-pose must isolate fingers beyond the proximal web.
            auto lateral=[&](const std::string& key){
                auto& b=target.at(key).bind;
                return std::abs(b[0]*b[12]+b[1]*b[13]+b[2]*b[14]);
            };
            for(auto& part:rig.parts)for(size_t j=0;j<part.skin.size();++j){
                auto& w=part.skin[j];
                auto& key=plan.targets.at(w.index[0]);
                if(key.find("Hand")==key.npos||key.find("Thumb")!=key.npos||
                   key.back()<'1'||key.back()>'3')continue;
                auto base=key.substr(0,key.size()-1);
                if(!target.count(base+"1")||!target.count(base+"2"))continue;
                float length=lateral(base+"2")-lateral(base+"1");
                if(length<.012f||std::abs(part.vertices[j][0])<lateral(base+"1")+.5f*length)continue;
                for(int k=1;k<4;k++)if(w.weight[k]>.001f){
                    auto& other=plan.targets.at(w.index[k]);
                    if(other.find("Hand")!=other.npos&&other.find("Thumb")==other.npos&&
                       other.back()>='1'&&other.back()<='3'&&!other.starts_with(base)){
                        if(std::abs(part.vertices[j][0])<lateral(base+"1")+.78f*length&&
                           supportedWeb(rig,plan,part.vertices[j],key,other))continue;
                        throw std::runtime_error("Cross-digit weight on "+key);
                    }
                }
            }
            // Compare winding against both the source and the fitted surface.
            // The reversed-normal fixture still holds unmodified positions.
            if(rig.profile=="CGSS"||rig.profile=="UMA"){
                size_t tested=0;
                for(size_t j=0;j<rig.parts.size();++j){
                    auto& part=rig.parts[j];
                    for(size_t k=0;k<part.triangles.size();k+=3){
                        auto first=part.triangles[k];
                        const auto& name=plan.targets.at(part.skin.at(first).index[0]);
                        if(!name.starts_with("RightHand")&&!name.starts_with("LeftHand"))continue;
                        auto facing=[&](const auto& vertices,bool source){
                            RigPoint p[3],normal{};
                            for(int i=0;i<3;++i){
                                auto id=part.triangles[k+i];
                                p[i]=vertices.at(id);
                                if(source){p[i][0]*=rig.x;p[i][2]*=rig.z;}
                                for(int q=0;q<3;++q)normal[q]+=part.normals.at(id)[q];
                            }
                            float dot=0;
                            for(int q=0;q<3;++q){
                                int x=(q+1)%3,y=(q+2)%3;
                                dot+=normal[q]*((p[1][x]-p[0][x])*(p[2][y]-p[0][y])-
                                                (p[1][y]-p[0][y])*(p[2][x]-p[0][x]));
                            }
                            return dot;
                        };
                        if(facing(reversed.parts.at(j).vertices,true)<-1.e-8f||
                           facing(part.vertices,false)<-1.e-8f)
                            throw std::runtime_error("Inverted hand triangle on "+name);
                        ++tested;
                    }
                }
                if(!tested)throw std::runtime_error("Missing hand geometry");
            }
            auto expressive=rig;
            auto changes=expressive.profile=="SEKAI"?SekaiFace::adapt(expressive):RefineLiveFace(expressive);
            if(!changes)throw std::runtime_error("Missing expression profile");
            auto surface=expressive;
            SpeechReplay speech(surface);
            if(replay)replayLips(surface,clips,speech);
            for(float hz:{30.f,60.f,120.f}){
                LipTransition lip;
                if(!lip.fit(surface)||lip.gap[24]<5||lip.gap[24]>35)
                    throw std::runtime_error("Invalid lip aperture");
                lip.spanMs=100;
                std::map<std::string,float> keys{{"mouth_024",0.f},{"mouth_025",0.f},{"mouth_026",41.f},{"eye_004",88.f}};
                lip.update(keys,0);
                for(float v:{100.f,0.f,100.f,100.f,100.f,0.f}){
                    auto prev=lip.after;
                    keys["mouth_024"]=v;
                    lip.update(keys,1000.f/hz);
                    if(std::abs(lip.after-prev)>std::min(5.f,200.f/hz)+.001f||keys["eye_004"]!=88)
                        throw std::runtime_error("Lip rate or eye isolation");
                }
                for(int j=0;j<30;++j){keys["mouth_024"]=0;lip.update(keys,1000.f/hz);}
                if(keys["mouth_024"]!=0)throw std::runtime_error("Lip closure drift");
                keys["mouth_024"]=100;lip.update(keys,250);
                if(keys["mouth_024"]!=100)throw std::runtime_error("Stale lip history");
                for(int j=0;j<8;++j){
                    keys["mouth_024"]=j%2?100.f:0.f;
                    keys["mouth_026"]=0;
                    lip.update(keys,1000.f/hz);
                    if(keys["mouth_024"]!=100.f)throw std::runtime_error("Blinking lip on empty track");
                }
                keys["mouth_024"]=0;
                keys["mouth_002"]=100;
                lip.update(keys,1000.f/hz);
                if(keys["mouth_024"]>=100||lip.emptyHolds!=4)throw std::runtime_error("Closed viseme suppressed");
                for(int j=0;j<30;++j){
                    keys["mouth_024"]=keys["mouth_002"]=0;
                    lip.update(keys,1000.f/hz);
                }
                if(lip.after!=0||lip.emptyHolds!=5)throw std::runtime_error("Held silence too long");
            }
            auto live=std::filesystem::path(argv[i]);live.replace_extension(".live");
            if(std::filesystem::exists(live)){
                HairField field;
                field.load(live,surface.profile);
                for(auto& hair:surface.parts)if(FaceKey(hair.meshName).find("hair")!=std::string::npos){
                    HairField gpu;
                    gpu.load(live,surface.profile);
                    gpu.prepare(surface,hair,1,1,true);
                    if(surface.profile=="SCSP"){
                        size_t corners=0;
                        for(auto& part:surface.parts){
                            if(FaceKey(part.meshName).find("hair")==std::string::npos)continue;
                            if(!gpu.strandUV.contains(&part))throw std::runtime_error("Missing hair UV mesh");
                            corners+=part.vertices.size();
                        }
                        if(!corners||gpu.matched!=corners||gpu.missing)throw std::runtime_error("Hair UV coverage");
                        for(auto& [part,uv]:gpu.strandUV)if(uv.size()!=part->vertices.size())throw std::runtime_error("UV count");
                        auto origin=EyePoint(target.at("Head").bind,gpu.fittedCenter);
                        if(!(HairField::dot(origin,origin)<.04f))throw std::runtime_error("Invalid head-relative center");
                        std::cout<<"gpuCorners="<<gpu.matched<<" scale="<<gpu.fittedScale<<" rms="<<gpu.fitError<<" ";
                    }
                    field.prepare(surface,hair,1024,1024);break;
                }
                if(field.samples.empty()||field.missing)throw std::runtime_error("Missing live hair inputs");
                field.albedo.resize(1024*1024,{128,88,82,255});
                auto front=field.albedo,side=front;
                field.render({0,0,1},front.data(),1);
                field.render({.8f,0,.6f},side.data(),1);
                // A hat can occlude the entire highlight band at eye level.
                // Still require actual non-constant reflection and deterministic replay.
                if(surface.profile=="SCSP"&&front==side&&front==field.albedo){
                    field.render({0,.8f,.6f},side.data(),1);
                    if(side==front)throw std::runtime_error("Static reflection");
                }else if(front==side||front==field.albedo)throw std::runtime_error("Static reflection");
                field.render({0,0,1},side.data(),1);
                if(front!=side)throw std::runtime_error("Reflection drift");
                field.render({0,0,1},side.data(),0);
                if(side!=field.albedo)throw std::runtime_error("Original colour lost");
                std::cout<<"reflection="<<field.samples.size()<<" ";
            }
            size_t jaws=0,irises=0;
            for(size_t j=0;j<surface.parts.size();++j){
                auto& p=surface.parts[j];auto name=FaceKey(p.meshName);
                if(name=="face"||name=="m_head"||(name=="m_face"&&surface.profile!="SCSP")){
                    std::vector<RigPoint> normals;
                    jaws+=FitJawNormals(p,normals);
                    for(auto& v:normals)if(!std::isfinite(v[1])||v[1]<-1||v[1]>1)
                        throw std::runtime_error("Invalid jaw normal");
                }
                if((name=="m_face"||name=="m_head")&&(surface.profile=="CGSS"||surface.profile=="UMA")){
                    auto n=AddIrisShapes(p,masks[j]);
                    if(n){
                        irises+=n;
                        bool hide=false;
                        for(auto& morph:p.morphs){
                            auto key=FaceKey(morph.name);
                            for(size_t k=0;k<morph.delta.size();k++)if(masks[j].at(k)>.5f){
                                if(key.starts_with("eye_")&&morph.delta[k][2]<-.00001f)
                                    throw std::runtime_error("Blink retracts iris behind sclera");
                                if(key=="iris_002"&&morph.delta[k][2]<-.01f)hide=true;
                            }
                        }
                        if(!hide)throw std::runtime_error("Explicit iris hide lost");
                        for(size_t k=0;k<p.vertices.size();++k)if(!masks[j][k]&&p.morphs.back().delta[k]!=RigPoint{})
                            throw std::runtime_error("Iris leaked into face");
                    }
                }
            }
            auto layers=AddEyeReflections(surface);
            size_t planes=0;
            for(auto& p:surface.parts){
                auto name=FaceKey(p.meshName);
                if(name!="eyes"&&!name.starts_with("eyesclera_")&&name!="externaleyereflection")continue;
                IrisPlane plane;
                if(!plane.fit(p)||plane.dx[0]>-10||plane.dy[1]<10)throw std::runtime_error("Iris orientation");
                auto repeated=p;
                for(int j=0;j<25;++j)for(int k=0;k<3;++k){
                    repeated.vertices.push_back(p.vertices[k]);repeated.uv.push_back(p.uv[k]);
                }
                IrisPlane duplicate;
                if(!duplicate.fit(repeated)||duplicate.center!=plane.center||duplicate.dx!=plane.dx||duplicate.dy!=plane.dy)
                    throw std::runtime_error("Iris follows corner multiplicity");
                for(auto& t:repeated.uv)t={.5f,.5f};
                IrisPlane collapsed;
                if(collapsed.fit(repeated))throw std::runtime_error("Degenerate iris mapping");
                if(plane.sample({.5f,.5f},move,0,0)[0]<.519f)throw std::runtime_error("Iris direction");
                for(auto uv:p.uv){
                    if(plane.sample(uv,{},0,0)!=uv)throw std::runtime_error("Iris rest pose");
                    for(auto x:plane.sample(uv,move,1,0))if(!(x>=0&&x<=1))throw std::runtime_error("Iris wrap");
                }
                ++planes;
            }
            if((surface.profile=="SCSP"||surface.profile=="MLTD")&&planes!=2+layers)
                throw std::runtime_error("Missing eye plane");
            std::cout<<"planes="<<planes<<" ";
            if((surface.profile=="CGSS"||surface.profile=="UMA")&&!irises)throw std::runtime_error("Missing iris");
            if(layers&&surface.profile!="MLTD")throw std::runtime_error("Unexpected reflections");
            std::cout<<"jaws="<<jaws<<" iris="<<irises<<" layers="<<layers<<" ";
            size_t lipParts=0,eyes=0;
            std::set<std::string> contractions;
            for(auto& p:expressive.parts){
                size_t channels=0;
                for(auto& shape:p.morphs){
                    auto key=FaceKey(shape.name);
                    if(key.starts_with("mouth_0"))++channels;
                    if(shape.delta.size()!=p.vertices.size())throw std::runtime_error("Shape size");
                    double sum=0,side=0;
                    for(size_t j=0;j<shape.delta.size();++j){
                        for(auto d:shape.delta[j])if(!std::isfinite(d))throw std::runtime_error("Bad shape");
                        auto dy=std::abs(shape.delta[j][1]);
                        if(key=="mouth_006"||key=="mouth_014"){
                            float dx=shape.delta[j][0];
                            if(dy>1e-6f||dx*p.vertices[j][0]>1e-9f)
                                throw std::runtime_error("Contraction changed mood or widened mouth");
                            if(std::abs(dx)>.0001f)contractions.insert(key);
                        }
                        sum+=dy;side+=dy*p.vertices[j][0];
                        if((key=="mouth_026"||key=="mouth_028"||key=="mouth_030")&&dy>1e-6)
                            throw std::runtime_error("Closed mouth opened");
                    }
                    if(sum>.001&&(key=="eye_004"||key=="eye_005"||key=="eye_011"||key=="eye_012")){
                        if((side>0)!=(key=="eye_004"||key=="eye_011"))throw std::runtime_error("Reversed wink");
                        eyes++;
                    }
                }
                if(channels&&channels!=(speech.direct.empty()?33:speech.direct.size()))
                    throw std::runtime_error("Partial lip profile");
                if(channels)lipParts++;
            }
            if(!lipParts||!eyes)throw std::runtime_error("Missing eyes or mouth");
            if(contractions.size()!=2)throw std::runtime_error("Missing closed lip contraction");
            std::cout<<"lipParts="<<lipParts<<" winkShapes="<<eyes<<" ";

            auto split=rig;
            SplitNeckSurface(split,plan);
            // Compare complete oriented triangles. Sorting lets us ignore the new
            // material order while still catching duplicate or dropped corners.
            auto triangles=[](const ExternalRig& model){
                std::multiset<std::string> result;
                for(const auto& part:model.parts){
                    for(size_t t=0;t<part.triangles.size();t+=3){
                        auto key=part.texture.string()+part.meshName;
                        auto append=[&](const auto& v){key.append(reinterpret_cast<const char*>(&v),sizeof(v));};
                        for(size_t c=0;c<3;c++){
                            const auto v=part.triangles.at(t+c);
                            append(part.vertices.at(v));append(part.normals.at(v));
                            append(part.uv.at(v));append(part.skin.at(v));
                            for(auto& morph:part.morphs)append(morph.delta.at(v));
                        }
                        result.insert(std::move(key));
                    }
                }
                return result;
            };
            if(triangles(split)!=triangles(rig))throw std::runtime_error("Neck split changed geometry");
            size_t neckCorners=0;
            auto chin=ChinLevel(expressive);
            size_t adjusted=0;
            size_t joined=0;
            for(const auto& p:split.parts){
                std::vector<RigPoint> normals;
                auto count=FitThroat(p,chin,split.profile=="CGSS"?0.f:.88f,normals,true);
                if(!p.neckSurface&&count)throw std::runtime_error("Non-neck changed");
                if(count){
                    auto original=normals;
                    std::vector<unsigned char> rim;
                    joined+=JoinThroatRim(split,p,normals,rim);
                    for(size_t j=0;j<normals.size();++j){
                        if(!rim.at(j)&&normals[j]!=original[j])throw std::runtime_error("Rim leak");
                        if(rim[j]&&(p.vertices[j][2]<0||normals[j][1]>-.55f))
                            throw std::runtime_error("Unexpected rim");
                    }
                }
                adjusted+=count;
                for(size_t j=0;j<normals.size();++j)if(normals[j]!=p.normals[j]){
                    if(!(std::abs(HairField::dot(normals[j],normals[j])-1.f)<.001f)||
                       p.vertices[j][1]<chin-.009f)throw std::runtime_error("Incorrect neck transition");
                }
            }
            if((split.profile=="CGSS")!=(adjusted==0))throw std::runtime_error("Neck profile");
            if(split.profile=="SCSP"&&!joined)throw std::runtime_error("Missing jaw rim");
            std::cout<<"throat="<<adjusted<<" joined="<<joined<<" ";
            for(const auto& p:split.parts)if(p.neckSurface)neckCorners+=p.vertices.size();
            std::cout<<"neckCorners="<<neckCorners<<" ";

            size_t hair=0,skirt=0;
            for(auto& name:weightedChains){
                if(name=="HAIR"||name=="skirt_GP"){
                    if(plan.secondary.count(name))throw std::runtime_error("moving shared pivot");
                    continue;
                }
                auto it=plan.secondary.find(name);
                if(it==plan.secondary.end() && !target.count(name))throw std::runtime_error("Unbound chain "+name);
                auto& mapped=it==plan.secondary.end()?name:it->second;
                if(!plan.weightedTargets.count(mapped)){
                    // After fitting a skirt, the same panel can be driven by the
                    // next joint of its chain. Verify on the original vertices.
                    auto digit=mapped.find_first_of("0123456789");
                    if(rig.profile!="SCSP"||digit==mapped.npos||mapped.substr(0,digit).find("Skirt")==mapped.npos)
                        throw std::runtime_error("No weighted target "+mapped);
                    double transferred=0;
                    for(size_t p=0;p<rig.parts.size();++p){
                        const auto& before=reversed.parts.at(p).skin;
                        const auto& after=rig.parts[p].skin;
                        for(size_t v=0;v<before.size();++v)for(int k=0;k<4;++k){
                            if(before[v].weight[k]<=0||reversed.bones.at(before[v].index[k])!=name)continue;
                            const auto& skin=after.at(v);
                            for(int l=0;l<4;++l)if(skin.weight[l]>0){
                                const auto& targetName=plan.targets.at(skin.index[l]);
                                if(targetName.starts_with(mapped.substr(0,digit))&&targetName.ends_with("_S")&&
                                   targetName.find_first_of("0123456789")==digit)
                                    transferred+=skin.weight[l]*before[v].weight[k];
                            }
                        }
                    }
                    if(transferred<1.)throw std::runtime_error("No weighted target "+mapped);
                    std::cout<<"redistributed="<<mapped<<"/"<<transferred<<" ";
                }
                if(mapped.find("Hair")!=std::string::npos)hair++;
                if(mapped.find("Skirt")!=std::string::npos||mapped.find("Jacket")!=std::string::npos)skirt++;
            }
            std::cout<<"weighted hair="<<hair<<" cloth="<<skirt<<" ";
            auto other=FitExternalRig(reversed,target,native?&carrier:nullptr);
            // These regression fixtures all have at least two broad exterior meshes.
            if(plan.invertedNormals==other.invertedNormals)throw std::runtime_error("normal orientation ambiguous");
            for(size_t j=0;j<rig.parts.size();++j){
                if(rig.parts[j].normals!=reversed.parts[j].normals ||
                   rig.parts[j].triangles!=reversed.parts[j].triangles)
                    throw std::runtime_error("normal reversal changed output");
            }
            std::set<std::string> used,names;
            size_t touched=0;
            for(auto& part:rig.parts){
                if(part.skin.size()!=part.vertices.size())throw std::runtime_error("skin");
                for(size_t j=0;j<part.vertices.size();j++){
                    const auto& w=part.skin[j];float sum=0;
                    for(int k=0;k<4;k++){
                        if(w.weight[k]==0)continue;
                        auto& name=plan.targets.at(w.index[k]);used.insert(name);
                        if(w.weight[k]<0||!std::isfinite(w.weight[k]))throw std::runtime_error("weight");
                        sum+=w.weight[k];if(name.ends_with("_S"))touched++;
                    }
                    if(std::abs(sum-1)>.0001f)throw std::runtime_error("sum");
                }
                for(auto& m:part.morphs){
                    if(m.delta.size()!=part.vertices.size())throw std::runtime_error("morph");
                    names.insert(m.name);
                }
            }
            for(auto name:{"Hips","Head","LeftFoot","RightFoot","LeftHand","RightHand","LeftArm","RightArm"})if(!used.count(name))throw std::runtime_error(name);
            auto broken=target;broken.erase("Hips");
            bool rejected=false;
            try{FitExternalRig(rig,broken);}catch(...){rejected=true;}
            if(!rejected)throw std::runtime_error("accepted missing hips");
            std::cout<<rig.profile<<" invertedNormals="<<plan.invertedNormals<<" axes="<<rig.x<<","<<rig.z<<" corners="<<plan.vertices<<" bones="<<used.size()<<" fallbackClusters="<<plan.fallback<<" dynamicWeights="<<touched<<" morphs="<<plan.morphs<<" unique="<<names.size()<<std::endl;
        }catch(const std::exception& e){std::cerr<<i<<" "<<e.what()<<std::endl;failures++;}
    }
    return failures;
}
