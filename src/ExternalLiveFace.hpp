#pragma once
#include "ExternalFbx.hpp"
#include "ExternalCgssHead.hpp"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <set>

namespace GakuActors {
inline std::string FaceKey(std::string key){
    auto sep=key.find_last_of(".|:");
    if(sep!=std::string::npos)key.erase(0,sep+1);
    for(auto& c:key)c=char(std::tolower(static_cast<unsigned char>(c)));
    return key;
}
inline std::string NumberedRole(const std::string& family,int n){
    return family+(n<10?"_00":"_0")+std::to_string(n);
}

// VL stores expressions and phonemes as separate tracks. Use the actual
// aperture of each track, not a max() over visually different phonemes.

// Channels 26 and 28 are inner mouth geometry. They must not attenuate the
// lips. Left and right winks also have independent ranges.
inline void LimitFaceGroups(std::map<std::string,float>& values,bool live){
    auto oral=[](const auto& k){return k=="mouth_026"||k=="mouth_028"||k=="mouth_030";};
    auto side=[](const auto& k){
        if(k=="eye_004"||k=="eye_011")return 1;
        if(k=="eye_005"||k=="eye_012")return 2;
        return 0;
    };
    float mouth=0,eyes[3]{};
    for(const auto& [k,v]:values){
        if(k.starts_with("mouth_")&&(!live||!oral(k)))mouth+=v;
        if(k.starts_with("eye_"))eyes[live?side(k):0]+=v;
    }
    for(auto& [k,v]:values){
        if(k.starts_with("mouth_")&&(!live||!oral(k))&&mouth>100.f)v*=100.f/mouth;
        if(!k.starts_with("eye_"))continue;
        auto s=live?side(k):0;
        auto limit=s?std::max(0.f,100.f-eyes[0]):100.f;
        if(eyes[s]>limit)v*=limit/eyes[s];
    }
}

// Measure one coherent central upper/lower lip pair on the fitted mesh.
// Keep the same vertices for every phoneme. This is the change in lip
// separation in mm, not a camera-space measurement of the mouth cavity.
struct LipTransition {
    using Weights=std::array<float,34>;
    Weights gap{},output{},motion{},limits{};
    float headWidthMm{},envelope{},openingScale=1.f;
    float spanMs{},before{},after{},fraction{1};
    bool initialized{};
    bool hadChannels{},sourceMotion{};
    unsigned long long emptyHolds{};
    static int role(const std::string& k){
        if(k.size()!=9||!k.starts_with("mouth_0")||k[7]<'0'||k[7]>'3'||k[8]<'0'||k[8]>'9')return 0;
        int i=10*(k[7]-'0')+k[8]-'0';
        return i<=33?i:0;
    }
    // Optional import-time anchors, in the same fitted space as the oral meshes.
    struct Markers {const ExternalPart* face{};size_t lower{},upper{};};
    bool fit(const ExternalRig& rig,bool separateLips=false,Markers* markers=nullptr){
        if(markers)*markers={};
        sourceMotion=rig.profile=="UMA"||rig.profile=="CGSS";
        float best=0;
        const ExternalPart* surface=nullptr;
        RigPoint center{};
        for(const auto& part:rig.parts){
            auto key=FaceKey(part.meshName);
            if(separateLips){
                auto lip=[](const std::string& n){return n=="唇"||n=="lips";};
                if(rig.profile!="PMX"||(!lip(key)&&!lip(FaceKey(part.pmxEnglish))))continue;
            }else if(!(rig.profile=="PMX"&&part.pmxSurface==ExternalPart::PmxSurface::Face)&&key!="face"&&key!="m_head"&&!(key=="m_face"&&rig.profile!="SCSP"))continue;
            auto it=std::find_if(part.morphs.begin(),part.morphs.end(),[](const auto& m){return FaceKey(m.name)=="mouth_024";});
            if(it==part.morphs.end())continue;
            // The SEKAI mouth mesh also contains a folded cavity. Its inner
            // pair moves farther for A, but stays sealed for the visible I.
            const RigMorph* narrow=nullptr;
            if(rig.profile=="SEKAI")for(auto& m:part.morphs)
                if(FaceKey(m.name)=="mouth_025"&&m.delta.size()==part.vertices.size())narrow=&m;
            for(size_t i=0;i<part.vertices.size();++i){
                auto u=part.vertices[i];
                if(std::abs(u[0])>.005f||u[2]<.035f||it->delta[i][1]>-.002f)continue;
                for(size_t j=0;j<part.vertices.size();++j){
                    auto v=part.vertices[j];
                    if(std::abs(v[0]-u[0])>.002f||std::abs(v[1]-u[1])>.003f||std::abs(v[2]-u[2])>.003f)continue;
                    float delta=it->delta[j][1]-it->delta[i][1];
                    if(narrow&&narrow->delta[j][1]-narrow->delta[i][1]<.001f)continue;
                    float score=delta-.3f*std::abs(v[0])+.12f*v[2];
                    if(delta<.005f||score<=best)continue;
                    best=score;
                    surface=&part;center=u;
                    if(markers)*markers={surface,i,j};
                    gap={};
                    for(auto& m:part.morphs)if(auto n=role(FaceKey(m.name)))
                        gap[n]=1000.f*(m.delta[j][1]-m.delta[i][1]);
                }
            }
        }
        if(!surface)return false;
        const auto& points=surface->vertices;
        auto [left,right]=std::minmax_element(points.begin(),points.end(),
            [](const auto& a,const auto& b){return a[0]<b[0];});
        headWidthMm=1000.f*((*right)[0]-(*left)[0]);
        // Sample the vertical motion range across the lip seam, not the
        // number of affected vertices (which depends on tessellation).
        motion={};
        for(auto& shape:surface->morphs)if(auto n=role(FaceKey(shape.name))){
            for(int x=-24;x<=24;x+=4){
                float lo=1.f,hi=-1.f;
                for(size_t i=0;i<points.size();++i){
                    auto p=points[i];
                    if(std::abs(p[0]*1000-x)>=2.5f||std::abs(p[1]-center[1])>=.008f||
                       std::abs(p[2]-center[2])>=.010f)continue;
                    float y=shape.delta[i][1];
                    lo=std::min(lo,y);hi=std::max(hi,y);
                }
                motion[n]+=4000.f*std::max(0.f,hi-lo);
            }
        }
        envelope=motion[24];
        return true;
    }
    // Upper bounds over 19 native face assets, rounded outwards by
    // measure_native_lips.py. Each numbered viseme has its own range.
    void fitOpening(float limitScale=1.f){
        constexpr int gapPermille[]={0,128,4,154,52,6,2,71,90,124,59,127,54,35,6,70,6,134,25,106,49,62,78,92,123,59,0,86,0,85,0,4,115,7};
        constexpr int rangePercent[]={0,474,216,516,287,203,99,218,309,436,222,503,272,272,98,262,214,474,137,365,183,194,319,285,393,198,102,345,84,358,0,63,351,228};
        limits.fill(1.f);
        if(headWidthMm>=120 && headWidthMm<=240 && gap[24]>=5 && gap[24]<=45){
            for(size_t i=1;i<gap.size();++i){
                // Exclude closed poses and auxiliary tongue/teeth tracks.
                if(gapPermille[i]<20||!(gap[i]>3&&gap[i]<=45))continue;
                float extent=i==24?envelope:motion[i];
                limits[i]=std::min(1.f,gapPermille[i]*.001f*headWidthMm/gap[i]*limitScale);
                if(extent>0)limits[i]=std::min(limits[i],rangePercent[i]*.01f*headWidthMm/extent*limitScale);
            }
        }
        openingScale=limits[24];
    }
    void constrain(std::map<std::string,float>& values)const{
        for(auto& [key,w]:values){
            int n=role(key);
            if(n&&limits[n]>0&&limits[n]<1){
                // Preserve quiet speech. Ease into a continuous, monotone
                // shoulder, retaining motion even near maximum opening.
                float limit=100.f*limits[n],start=.7f*limit;
                if(w>start){
                    float u=(std::min(w,100.f)-start)/(100.f-start);
                    float ratio=(limit-start)/(100.f-start);
                    w=start+(limit-start)*u/(ratio+(1-ratio)*u);
                }
            }
        }
    }
    float aperture(const Weights& weights)const{
        float result=0;
        for(size_t i=1;i<gap.size();++i)result+=gap[i]*weights[i]*.01f;
        return result;
    }
    void update(std::map<std::string,float>& values,float ms){
        Weights target{};
        for(auto& [key,w]:values)if(auto n=role(key))target[n]=w;
        before=aperture(target);
        fraction=1;
        // A silent sample (every numbered mouth track absent) can alternate
        // with valid poses while VL updates the face. A closed viseme still
        // carries a weight, even when its aperture is zero. Bridge only the
        // first empty tick; sustained silence must return to the rest pose.
        bool active=std::any_of(target.begin()+1,target.end(),[](float w){return w>.01f;});
        bool bridge=spanMs>0&&hadChannels&&!active&&ms>0&&ms<=50.f;
        hadChannels=active;
        if(bridge){
            for(auto& [key,w]:values)if(auto n=role(key))w=output[n];
            ++emptyHolds;
            fraction=0;
            return;
        }
        if(initialized&&spanMs>0&&ms>0&&ms<200){
            // Only constrain discontinuities. A single interpolation fraction
            // keeps the tongue, lip ink, face and teeth in the same pose.
            float step=20.f*std::min(ms,25.f)/spanMs;
            float distance=std::abs(before-after);
            if(distance>step)fraction=step/distance;
            // Equal apertures can still swap the jaw, teeth and corners in
            // one tick. Limit the actual phoneme crossfade as a group.
            if(sourceMotion&&active&&before>.01f){
                float entering=0,leaving=0;
                for(size_t i=1;i<target.size();++i){
                    if(i==26||i==28||i==30)continue;
                    float diff=target[i]-output[i];
                    entering+=std::max(diff,0.f);leaving+=std::max(-diff,0.f);
                }
                float change=std::max(entering,leaving);
                float limit=100.f*ms/spanMs;
                if(change>limit)fraction=std::min(fraction,limit/change);
            }
        }
        for(auto& [key,w]:values)if(auto n=role(key)){
            output[n]=(fraction==1||(sourceMotion&&(n==26||n==28||n==30)))?w:std::lerp(output[n],target[n],fraction);
            w=output[n];
        }
        after=aperture(output);
        initialized=true;
    }
};

namespace native_lips {
    struct Lip {const char* basis;float gap;float corner;float width=0;};
    // Gap in mm measured between coincident central lip vertices in the
    // reference bind mesh. Corner offsets preserve a sealed lip at rest.
    static constexpr Lip lips[]={
        {"",0,0},{"a",19.3f,-1},{"",0,2.5f},{"a",23.5f,1.4f},{"e",6.8f,1},
        {"",0,-1.15f,-1.21f},{"",0,0,-3.2f},{"u",10,0},{"o",14.2f,0},{"a",19.9f,-1},
        {"u",9.7f,0},{"a",20.2f,-1.2f},{"e",7,-.6f},{"e",4.1f,-.5f},
        {"",0,0,-4.82f},{"i",10.4f,0},{"",0,2.36f,.79f},{"a",22.3f,2},{"u",3.7f,0},
        {"a",16.5f,-.7f},{"i",6.5f,-.4f},{"u",10.7f,0},{"e",12.6f,-.6f},
        {"o",14.2f,0},{"a",17,0},{"i",7.3f,0},{"",0,0},{"e",11.3f,0},
        {"",0,0},{"e",9.5f,-.4f},{"",0,0},{"",0,.7f,-2.91f},{"a",11.4f,0},{"",0,0}
    };
}

// Transfer only native opening tracks to the five authored visemes. Keep
// tongue, teeth and lip ink together. Never allocate a full mesh per track.
struct PmxSpeech {
    struct Track { int index;std::string target;float scale; };
    std::vector<Track> tracks;
    std::set<std::string> targets;
    LipTransition::Weights measured{};
    void bind(const ExternalRig& rig,const std::map<std::string,int>& channels){
        if(rig.profile!="PMX"&&rig.profile!="SEKAI")return;
        std::map<char,int> vowels{{'a',24},{'i',25},{'u',21},{'e',27},{'o',23}};
        std::set<std::string> authored;
        for(auto& p:rig.parts)for(auto& m:p.morphs)authored.insert(FaceKey(m.name));
        LipTransition meter;
        // A separate lip sheet may contain the closed pair missing on the
        // face. Never measure ink, teeth or the mouth cavity as an aperture.
        if(meter.fit(rig)||meter.fit(rig,true))measured=meter.gap;
        for(auto [v,id]:vowels){
            auto key=NumberedRole("mouth",id);
            if(!authored.count(key)||!channels.count(key))continue;
            targets.insert(key);
            float gap=measured[id];
            if(!(gap>=2&&gap<=45))gap=native_lips::lips[id].gap;
            for(int n=1;n<=33;n++){
                auto& spec=native_lips::lips[n];
                if(*spec.basis!=v||spec.gap<=0)continue;
                auto source=NumberedRole("mouth",n);
                if(n!=id&&authored.count(source))continue;
                auto it=channels.find(source);
                if(it==channels.end())continue;
                // A normalized blend cannot exceed the authored aperture.
                // Borrow rounded O for U, open A for I/E, retaining the
                // original corner shape and the same blend on inner surfaces.
                int wider=v=='u'?23:24;
                auto wide=NumberedRole("mouth",wider);
                float mix=0;
                if(id!=24&&spec.gap>gap&&measured[id]>=2&&measured[wider]>gap+1&&
                   measured[wider]<=45&&authored.count(wide)&&channels.count(wide))
                    mix=std::min(v=='i'?.30f:.55f,(spec.gap-gap)/(measured[wider]-gap));
                if(mix>0)tracks.push_back({it->second,wide,mix});
                tracks.push_back({it->second,key,std::min(1.f,spec.gap/gap)-mix});
            }
        }
        // Missing closed poses still convey a deliberate closed sample.
        // Keep this signal for LipTransition without adding dummy geometry
        // or treating the separate tongue/teeth tracks as lip motion.
        if(rig.profile=="SEKAI"&&!targets.empty())for(int n=1;n<=33;++n){
            const auto& spec=native_lips::lips[n];
            if(spec.gap>0||(!spec.corner&&!spec.width))continue;
            auto key=NumberedRole("mouth",n);
            auto it=channels.find(key);
            if(it==channels.end()||authored.contains(key))continue;
            targets.insert(key);
            tracks.push_back({it->second,key,1.f});
        }
    }
    template<class Read>
    void update(std::map<std::string,float>& values,Read read)const{
        for(auto& key:targets)values[key]=0;
        for(auto& t:tracks)values[t.target]+=read(t.index)*t.scale;
    }
};
// Earlier MLTD exports baked 77% of a blink into a full-closure slot.
// Recognize the complete old delta fields, including an independent partial
// channel, before replacing any values. Preserve authored and one-eye keys.
inline bool RestoreMltdClosure(ExternalPart& part){
    if(FaceKey(part.meshName)!="face")return false;
    RigMorph *left=nullptr,*right=nullptr,*closed=nullptr,*partial=nullptr;
    for(auto& m:part.morphs){
        auto key=FaceKey(m.name);
        auto slot=key=="e_metoji_l"?&left:key=="e_metoji_r"?&right:
                  key=="eye_003"?&closed:key=="eye_013"?&partial:nullptr;
        if(!slot)continue;
        if(*slot||m.delta.size()!=part.vertices.size())return false;
        *slot=&m;
    }
    if(!left||!right||!closed||!partial)return false;
    constexpr float tolerance=1.e-7f;
    bool l=false,r=false;
    for(size_t i=0;i<part.vertices.size();++i){
        const auto& a=left->delta[i];const auto& b=right->delta[i];
        l|=std::abs(a[1])>tolerance;
        r|=std::abs(b[1])>tolerance;
        for(int j=0;j<3;++j){
            const float full=a[j]+b[j];
            if(!(std::abs(closed->delta[i][j]-.77f*full)<=tolerance&&
                 std::abs(partial->delta[i][j]-.70f*full)<=tolerance))return false;
        }
    }
    if(!l||!r)return false;
    for(size_t i=0;i<part.vertices.size();++i)for(int j=0;j<3;++j)
        closed->delta[i][j]=left->delta[i][j]+right->delta[i][j];
    return true;
}
inline size_t RefineLiveFace(ExternalRig& rig,bool* sourceVowels=nullptr){
    using native_lips::lips;
    const bool sc=rig.profile=="SCSP",ml=rig.profile=="MLTD";
    const bool cg=rig.profile=="CGSS";
    if(cg)CgssHead::lightEyeSheets(rig);
    if(!sc&&!ml&&!cg&&rig.profile!="UMA")return 0;
    // Measure one pair on the face, never separately on teeth, ink or
    // tongue. Their displacement is not a measurement of the lip aperture.
    auto channels=[ml](const ExternalPart& part){
        std::map<std::string,size_t> names;
        for(size_t i=0;i<part.morphs.size();++i){
            auto key=FaceKey(part.morphs[i].name);
            if(ml&&key.starts_with("m_"))key.erase(0,2);
            names.emplace(key,i);
        }
        if(names.count("sourcepose_a"))names["a"]=names.at("sourcepose_a");
        return names;
    };
    auto complete=[](const auto& names){
        for(auto key:{"a","i","u","e","o","mouth_003"})if(!names.count(key))return false;
        return true;
    };
    std::array<float,5> aperture{};
    bool faceAperture=false;
    float best=0;
    for(const auto& part:rig.parts){
        auto key=FaceKey(part.meshName);
        if(key!="face"&&key!="m_head"&&!(key=="m_face"&&!sc))continue;
        auto names=channels(part);
        if(!complete(names))continue;
        const auto& a=part.morphs.at(names.at("a")).delta;
        for(size_t i=0;i<a.size();++i){
            auto u=part.vertices.at(i);
            if(std::abs(u[0])>.005f||u[2]<.035f||a[i][1]>-.002f)continue;
            for(size_t j=0;j<a.size();++j){
                auto v=part.vertices.at(j);
                if(std::abs(v[0]-u[0])>.002f||std::abs(v[1]-u[1])>.003f||std::abs(v[2]-u[2])>.003f)continue;
                float gap=a[j][1]-a[i][1];
                float score=gap+.12f*v[2]-.3f*std::abs(v[0]);
                if(score<=best||gap<.005f||gap>.045f)continue;
                best=score;
                faceAperture=key=="face";
                for(size_t c=0;c<5;++c){
                    const auto& delta=part.morphs.at(names.at(std::string(1,"aiueo"[c]))).delta;
                    float size=(delta.at(j)[1]-delta.at(i)[1])*1000;
                    aperture[c]=size>1&&size<=45?size:0;
                }
            }
        }
    }
    // SCSP's fitted jaw ink may have A/I/E/O only. source_job.channels
    // repeats these as provisional numbered keys, including A on closed
    // 026/028. Accept only the exporter's aliases behind a measured face.
    auto sparseJawInk=[&](const ExternalPart& part,const auto& names){
        if(!sc||!faceAperture||FaceKey(part.meshName)!="faceline"||names.count("u")||
           part.vertices.empty()||names.size()!=part.morphs.size())return false;
        for(auto key:{"a","i","e","o"})
            if(!names.count(key)||part.morphs[names.at(key)].delta.size()!=part.vertices.size())return false;
        for(int n:{3,6,14,26,28})if(!names.count(NumberedRole("mouth",n)))return false;
        for(auto& [key,i]:names)if(key.starts_with("mouth_0")){
            const char* basis=nullptr;
            switch(LipTransition::role(key)){
            case 1:case 3:case 9:case 11:case 13:case 17:case 26:case 28:case 29:basis="a";break;
            case 2:case 5:case 6:case 14:case 16:case 31:case 33:basis="i";break;
            case 4:case 12:case 22:basis="e";break;
            default:return false;
            }
            if(part.morphs[i].delta!=part.morphs[names.at(basis)].delta)return false;
        }
        return true;
    };
    size_t changed=0;
    for(auto& part:rig.parts){
        auto names=channels(part);
        const bool authored=names.count("sourcepose_a")!=0;
        if(ml&&RestoreMltdClosure(part))++changed;
        // Resolve left/right after axis conversion, including split eyelash parts.
        for(auto& m:part.morphs){
            auto key=FaceKey(m.name);
            if(key!="eye_004"&&key!="eye_005"&&key!="eye_011"&&key!="eye_012")continue;
            double center=0,total=0;
            for(size_t i=0;i<m.delta.size();++i){
                float w=std::abs(m.delta[i][1]);center+=part.vertices[i][0]*w;total+=w;
            }
            if(total>0&&std::abs(center/total)>.005){
                m.name=NumberedRole("eye",(key.starts_with("eye_01")?11:4)+(center<0?1:0));
                ++changed;
            }
        }
        const bool sparse=!complete(names);
        if((sparse&&!sparseJawInk(part,names))||(!sc&&!best))continue;
        if(sc&&sourceVowels&&FaceKey(part.meshName)=="face")*sourceVowels=true;
        std::vector<RigMorph> out;
        for(int n=1;n<=33;++n){
            const auto& spec=lips[n];
            std::string base=spec.gap>0?spec.basis:"a";
            // The jaw line follows its authored vowels only. Bind position
            // is the original pose for missing U and sealed visemes.
            if(sparse&&(!spec.gap||!names.count(base))){
                out.push_back({NumberedRole("mouth",n),std::vector<RigPoint>(part.vertices.size())});
                continue;
            }
            const auto& shape=part.morphs.at(names.at(base));
            // SCSP exports real vowel deltas for lips, teeth, ink and tongue.
            // The live track selects a vowel and already supplies its weight.
            if(sc&&spec.gap>0){
                out.push_back({NumberedRole("mouth",n),shape.delta});
                continue;
            }
            const auto idx=std::string("aiueo").find(base);
            // Never extrapolate an authored vowel. Leave unmeasurable
            // channels at their source amplitude, including closed poses.
            const float amount=spec.gap<=0?0.f:aperture.at(idx)>0?
                std::min(1.f,spec.gap/aperture.at(idx)):1.f;
            RigMorph dst{NumberedRole("mouth",n),shape.delta};
            for(size_t i=0;i<dst.delta.size();++i){
                auto& d=dst.delta[i];
                auto p=part.vertices.at(i);
                float motion=std::min(1.f,(std::abs(d[0])+std::abs(d[1])+std::abs(d[2]))/.0025f);
                for(float& c:d)c*=amount;
                // A uniform warp of both lip rims also keeps closed expressions sealed.
                auto distance=std::abs(p[0]+d[0]);
                float corner=std::min(1.f,distance/.014f);
                // Native closed poses 006 and 014 contract horizontally.
                // Never infer mood from aperture or double a source clip's corners.
                if(!authored||!spec.gap)d[1]+=.001f*spec.corner*corner*corner*motion;
                d[0]+=.001f*spec.width*std::clamp(p[0]/.014f,-1.f,1.f)*motion;
            }
            out.push_back(std::move(dst));
        }
        std::erase_if(part.morphs,[&](const auto& m){
            auto key=FaceKey(m.name);
            if(ml&&key.starts_with("m_"))key.erase(0,2);
            return key=="sourcepose_a"||key.starts_with("mouth_0")||(key.size()==1&&std::string("aiueo").find(key)!=std::string::npos);
        });
        for(auto& m:out)part.morphs.push_back(std::move(m));
        changed+=out.size();
    }
    return changed;
}
}

