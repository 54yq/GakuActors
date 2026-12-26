#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string_view>

namespace GakuActors::pmx_model {
// PMX expands every triangle into independent corners. Accumulate the
// one-ring once per coincident, similarly oriented surface, including UV seams.
inline std::vector<RigPoint> strandNormals(const ExternalPart& p,float strength){
    auto out=p.normals;
    if(strength<=0)return out;
    auto dot=[](const RigPoint& a,const RigPoint& b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
    auto unit=[&](RigPoint a,RigPoint fallback){
        float len=std::sqrt(dot(a,a));
        if(!(len>1.e-6f))return fallback;
        for(auto& x:a)x/=len;
        return a;
    };
    struct Group {RigPoint axis,sum;};
    std::map<RigPoint,std::vector<Group>> groups;
    std::vector<size_t> slot(out.size());
    for(size_t i=0;i<out.size();i++){
        auto& rows=groups[p.vertices.at(i)];
        auto& n=p.normals[i];
        size_t k=0;
        while(k<rows.size()&&dot(rows[k].axis,n)<.75f)++k;
        if(k==rows.size())rows.push_back({n,{}});
        slot[i]=k;
    }
    for(int pass=0;pass<2;pass++){
        for(auto& [pos,rows]:groups)for(auto& g:rows)g.sum={};
        for(size_t i=0;i+2<p.triangles.size();i+=3)for(int j=0;j<3;j++){
            auto id=p.triangles[i+j];
            auto& n=out.at(id);
            auto& sum=groups.at(p.vertices[id])[slot[id]].sum;
            for(int k=0;k<3;k++){
                auto& m=out.at(p.triangles[i+k]);
                float d=dot(n,m);
                if(d<.45f)continue;
                for(int c=0;c<3;c++)sum[c]+=d*m[c];
            }
        }
        for(size_t i=0;i<out.size();i++){
            auto n=out[i];
            auto mean=unit(groups.at(p.vertices[i])[slot[i]].sum,n);
            for(int c=0;c<3;c++)n[c]+=strength*(mean[c]-n[c]);
            out[i]=unit(n,out[i]);
        }
    }
    return out;
}
inline std::string folded(std::string name){
    for(char& c:name)if((unsigned char)c<128)c=char(std::tolower((unsigned char)c));
    return name;
}
inline bool containsAny(const std::string& text,std::initializer_list<std::string_view> words){
    for(auto word:words)if(text.find(word)!=text.npos)return true;
    return false;
}
using Surface=ExternalPart::PmxSurface;
inline bool oralName(const std::string& n){
    return n=="口"||n=="唇"||n=="lip"||n=="lips"||
        containsAny(n,{"口内","口中","口腔","歯","齿","齒","舌","tooth","teeth","mouth","tongue"});
}
inline bool oralDetail(const ExternalPart& part){
    if(part.pmxSurface!=Surface::Detail||part.diffuse[3]<.999f)return false;
    auto n=folded(part.authoredName),en=folded(part.pmxEnglish);
    if(containsAny(n+" "+en,{"線","线","line","ink","shadow","mask","影","遮罩"}))return false;
    return oralName(n)||oralName(en);
}
inline Surface classify(const std::string& raw){
    auto n=folded(raw);
    if(containsAny(n,{"飾","饰","アクセ","accessory","ornament","hairpin","髪留","髪飾","发夹","发带","hairband","ribbon","リボン"}))return Surface::Body;
    if(containsAny(n,{"目影","眼影","eyeshadow","eye_shadow","目の影","瞼影","顔影","face_shadow"}))return Surface::Shadow;
    if(containsAny(n,{"目白","白目","眼白","sclera","eyewhite","eye_white","eye white","eye-white"}))return Surface::White;
    if(oralName(n)||containsAny(n,{"眉","睫","まつげ","まつ毛","睫毛","二重","アイライン","eyeline","eyelid","lash","brow","口线","口線","鼻線"}))return Surface::Detail;
    if(containsAny(n,{"目光","眼光","瞳光","目hl","瞳hl","ハイライト","catchlight","eyelight","eye_light","eye_highlight","瞳ハイ"})&&!containsAny(n,{"hair","髪","发"}))return Surface::Glint;
    if(n=="eye_l"||n=="eye_r"||n=="left_eye"||n=="right_eye"||n=="目"||n=="眼"||n=="眼睛"||n=="eye"||n=="eyes"||n=="m_eye"||
       containsAny(n,{"虹彩","瞳","瞳孔","iris","pupil","眼球","黒目","黑目","アイリス"}))return Surface::Iris;
    if(containsAny(n,{"hair","ヘア","髪","头发","前发","后发","发丝","髮","刘海","もみあげ"})||n=="发"||n=="发+")return Surface::Hair;
    if(containsAny(n,{"顔","颜","脸","臉","face","フェイス"}))return Surface::Face;
    return Surface::Body;
}
inline Surface materialSurface(const std::string& name,float alpha){
    if(alpha<.999f&&containsAny(folded(name),{"eyewhiteshadow","eyewhite_shadow","hairshadow","hair_shadow"}))
        return Surface::Shadow;
    return classify(name);
}
inline bool eyeBone(const std::string& name){
    auto n=folded(name);
    return n=="左目"||n=="右目"||n=="左眼"||n=="右眼"||n=="eye_l"||n=="eye_r"||
        n=="lefteye"||n=="righteye"||n=="left_eye"||n=="right_eye"||
        n=="eye.l"||n=="eye.r"||n=="左目光"||n=="右目光"||
        n=="eye_l_ctrl"||n=="eye_r_ctrl";
}
inline bool humanoid(const std::string& name){
    if(name=="Hips"||name=="Spine"||name=="Spine1"||name=="Spine2"||name=="Neck"||name=="Head")return true;
    auto offset=name.starts_with("Left")?4:name.starts_with("Right")?5:0;
    if(!offset)return false;
    auto role=name.substr(offset);
    static const std::set<std::string> limbs={"Arm","ForeArm","Hand","UpLeg","Leg","Foot","ToeBase","Shoulder","Arm_Roll_H","ForeArm_Roll_H"};
    return limbs.count(role)||role.starts_with("HandThumb")||role.starts_with("HandIndex")||
        role.starts_with("HandRing")||role.starts_with("HandMiddle")||role.starts_with("HandPinky");
}
inline bool secondaryBone(const std::string& n){
    return containsAny(folded(n),{"hair","skirt","apron","bust","opai"});
}
// Never merge joints by the shortened display labels saved by MMD.
inline void resolveAliases(std::vector<std::string>& bones,const std::vector<std::string>& english){
    auto token=[](std::string s){
        std::erase_if(s,[](char c){return c=='_'||c=='-'||c==' ';});
        return folded(s);
    };
    std::map<std::string,std::string> roles;
    for(auto k:{"Hips","Spine","Spine1","Spine2","Neck","Head"})roles[token(k)]=k;
    for(std::string side:{"Left","Right"})
        for(auto k:{"Shoulder","Arm","ForeArm","Hand","UpLeg","Leg","Foot","ToeBase"})
            roles[token(side+k)]=side+k;
    std::map<std::string,std::vector<size_t>> matches;
    for(size_t i=0;i<bones.size();++i){
        const auto& n=bones[i];
        if(humanoid(n)||eyeBone(n)||secondaryBone(n))continue;
        auto a=roles.find(token(n)),b=roles.find(token(english.at(i)));
        if(a!=roles.end()&&b!=roles.end()&&a!=b)continue;
        if(humanoid(english[i])&&b==roles.end()){
            // Numbered finger and roll bones retain the established mapping.
            if(a==roles.end())matches[english[i]].push_back(i);
            continue;
        }
        if(a==roles.end())a=b;
        if(a!=roles.end())matches[a->second].push_back(i);
    }
    for(auto& [key,ids]:matches)
        if(ids.size()==1&&std::find(bones.begin(),bones.end(),key)==bones.end())bones[ids[0]]=key;
}
inline bool wingBone(const std::string& name){
    auto n=folded(name);
    return n.starts_with("wing")||containsAny(n,{"_wing","翅膀","翼骨"});
}

// Resolve parents by PMX index before names are flattened. This also handles
// duplicate helper names and long chains that cross several body regions.
inline void adapt(ExternalRig& rig,const std::vector<int>& parents){
    auto& bones=rig.bones;
    const int count=int(bones.size());
    std::vector<int> anchor(count,-1);
    std::vector<bool> eye(count),bindable(count),isEye(count),isHair(count),wing(count);
    int wingRoot=-1;
    for(int i=0;i<count;++i){
        bindable[i]=humanoid(bones[i])||secondaryBone(bones[i]);
        isEye[i]=eyeBone(bones[i]);
        isHair[i]=folded(bones[i]).find("hair")!=std::string::npos;
        wing[i]=wingBone(bones[i]);
        if(bones[i]=="Spine1"||(wingRoot<0&&bones[i]=="Spine"))wingRoot=i;
    }
    for(int i=0;i<count;++i){
        int j=i;bool onWing=false;
        for(int depth=0;j!=-1;++depth){
            if(j<0||j>=count||depth>=count)throw std::runtime_error("PMX 骨骼父级无效或循环");
            if(isEye[j])eye[i]=true;
            onWing=onWing||wing[j];
            if(anchor[i]<0&&bindable[j])anchor[i]=j;
            j=parents[j];
        }
        // A wing branch parented to a free controller can be physically
        // closest to a wrist. Use the same torso anchor as wing sidecars,
        // only when no authored body or secondary ancestor already exists.
        if(anchor[i]<0)anchor[i]=onWing&&wingRoot>=0?wingRoot:i;
    }
    for(auto& part:rig.parts){
        bool eyeSurface=part.pmxSurface==Surface::Iris||part.pmxSurface==Surface::Glint;
        bool mixed=part.pmxSurface==Surface::Face||part.pmxSurface==Surface::Body;
        bool animatedHair=false;
        if(eyeSurface||mixed)part.pmxEyes.reserve(part.skin.size());
        for(auto& w:part.skin){
            float amount=0;
            for(int k=0;k<4;k++)if(w.weight[k]>0){
                int source=w.index[k];
                if(eye[source])amount+=w.weight[k];
                int resolved=anchor[source];
                if(source!=resolved)++rig.parentInfluences;
                w.index[k]=resolved;
                // Helpers can collapse onto the same parent. Keep each joint
                // once, retaining total influence and the original eye mask.
                for(int j=0;j<k;++j)if(w.weight[j]>0&&w.index[j]==resolved){
                    w.weight[j]+=w.weight[k];w.weight[k]=0;break;
                }
                if(isHair[resolved])animatedHair=true;
            }
            int next=0;
            for(int k=0;k<4;++k)if(w.weight[k]>0){
                w.index[next]=w.index[k];w.weight[next++]=w.weight[k];
            }
            for(;next<4;++next){w.index[next]=0;w.weight[next]=0;}
            if(eyeSurface||mixed)part.pmxEyes.push_back(eyeSurface?1.f:amount);
        }
        if(!eyeSurface&&std::none_of(part.pmxEyes.begin(),part.pmxEyes.end(),[](float f){return f>0;}))part.pmxEyes.clear();
        // A whole partition driven by eye branches is an eye layer even
        // when it shares a generic face atlas. Never reclassify mixed skin.
        if(mixed&&!part.pmxEyes.empty()&&std::all_of(part.pmxEyes.begin(),part.pmxEyes.end(),
                [](float w){return w>=.999f;})){
            auto n=folded(part.authoredName);
            part.pmxSurface=(n=="hl"||n.starts_with("hl_")||n.ends_with("_hl")||
                containsAny(n,{"highlight","glint","光点"}))?Surface::Glint:Surface::Iris;
        }
        // The shared fitter uses this tag to constrain the lever of long locks.
        if(part.pmxSurface==Surface::Hair&&animatedHair)part.meshName="hair";
    }
}
// The shared fitter adjusts weights at anatomical seams. Preserve explicit
// rigid decorations and wrist-only meshes that have no finger weights.
inline RigPlan fit(ExternalRig& rig,const TargetRig& target,const NativeSkirtSkin* native=nullptr){
    struct Restore {size_t part;std::vector<RigWeight> skin;};
    std::vector<Restore> restore;
    for(size_t i=0;i<rig.parts.size();++i){
        const auto& p=rig.parts[i];
        if(p.attachment!=ExternalPart::Attachment::None||p.pmxSurface==Surface::Hair)continue;
        std::set<std::string> keys;
        for(const auto& w:p.skin)for(int k=0;k<4;k++)if(w.weight[k]>0)keys.insert(rig.bones.at(w.index[k]));
        bool rigid=keys.size()==1&&humanoid(*keys.begin());
        bool wrist=!keys.empty()&&std::all_of(keys.begin(),keys.end(),[](const std::string& key){
            return key.ends_with("Hand")||key.ends_with("ForeArm_Roll_H")||key.ends_with("ForeArm");
        });
        if(rigid||wrist)restore.push_back({i,p.skin});
    }
    auto plan=FitExternalRig(rig,target,native);
    std::map<std::string,int> ids;
    for(size_t i=0;i<plan.targets.size();++i)ids.emplace(plan.targets[i],int(i));
    for(auto& entry:restore){
        bool valid=true;
        for(auto& w:entry.skin)for(int k=0;k<4;++k)if(w.weight[k]>0){
            auto it=ids.find(rig.bones.at(w.index[k]));
            if(it==ids.end()){valid=false;break;}
            w.index[k]=it->second;
        }
        if(valid)rig.parts.at(entry.part).skin=std::move(entry.skin);
    }
    return plan;
}

inline float twistFraction(const std::string& name){
    if(!containsAny(name,{"腕捩","腕捻","手捩","手捻"}))return 1;
    if(name.ends_with("1")||name.ends_with("１"))return .25f;
    if(name.ends_with("2")||name.ends_with("２"))return .5f;
    if(name.ends_with("3")||name.ends_with("３"))return .75f;
    return 1;
}
inline void blendTwists(ExternalRig& rig,const std::vector<std::string>& original){
    std::map<int,std::pair<int,float>> twists;
    for(size_t i=0;i<rig.bones.size();++i){
        auto f=twistFraction(original[i]);
        auto key=rig.bones[i];
        if(f==1||!key.ends_with("_Roll_H"))continue;
        auto limb=std::find(rig.bones.begin(),rig.bones.end(),key.substr(0,key.size()-7));
        if(limb!=rig.bones.end())twists.emplace(int(i),std::make_pair(int(limb-rig.bones.begin()),f));
    }
    if(twists.empty())return;
    for(auto& p:rig.parts)for(auto& w:p.skin){
        bool used=false;
        for(int k=0;k<4;k++)used|=w.weight[k]>0&&twists.count(w.index[k]);
        if(!used)continue;
        std::map<int,float> sums;
        for(int k=0;k<4;k++)if(w.weight[k]>0){
            auto id=w.index[k];
            if(auto it=twists.find(id);it!=twists.end()){
                auto [limb,f]=it->second;
                sums[limb]+=w.weight[k]*(1-f);sums[id]+=w.weight[k]*f;
            }else sums[id]+=w.weight[k];
        }
        std::vector<std::pair<float,int>> sorted;
        for(auto [id,mass]:sums)sorted.emplace_back(mass,id);
        std::sort(sorted.rbegin(),sorted.rend());
        sorted.resize(4);
        float sum=0;
        for(auto [mass,id]:sorted)sum+=mass;
        for(int k=0;k<4;k++){w.index[k]=sorted[k].second;w.weight[k]=sorted[k].first/sum;}
    }
}

inline std::string channel(std::string name){
    static const std::map<std::string,std::string> channels={
        {"あ","mouth_024"},{"い","mouth_025"},{"う","mouth_021"},{"え","mouth_027"},{"お","mouth_023"},
        {"a","mouth_024"},{"i","mouth_025"},{"u","mouth_021"},{"e","mouth_027"},{"o","mouth_023"},
        {"まばたき","eye_001"},{"瞬き","eye_001"},{"blink","eye_001"},{"眨眼","eye_001"},
        {"笑い","eye_003"},{"笑眼","eye_003"},{"smile eyes","eye_003"},
        {"ウィンク","eye_005"},{"ウィンク右","eye_004"},{"ウィンク２","eye_012"},{"ｳｨﾝｸ２右","eye_011"},
        {"ウィンク２右","eye_011"},{"wink_l","eye_005"},{"wink_r","eye_004"}
    };
    auto n=folded(name);
    if(n=="瞳小"||n=="瞳縮小"||n=="iris_small"||n=="pupil small")return "iris_001";
    if(auto it=channels.find(n);it!=channels.end())return it->second;
    if((n.starts_with("mouth_")||n.starts_with("eye_")||n.starts_with("brow_"))&&
       n.size()==n.find('_')+4&&n.find_first_not_of("0123456789",n.size()-3)==n.npos)return n;
    return {};
}
// The native eye driver moves layered irises and catchlights together.
// Keep the authored lid closure deltas, including depth motion.
inline int irisShapes(ExternalRig& rig){
    RigPoint center[2]{};
    double total[2]{};
    for(auto& p:rig.parts)if(p.pmxSurface!=Surface::Glint){
        for(size_t i=0;i<p.pmxEyes.size();++i){
            auto v=p.vertices[i];int side=v[0]>0;
            for(int k=0;k<3;++k)center[side][k]+=v[k]*p.pmxEyes[i];
            total[side]+=p.pmxEyes[i];
        }
    }
    for(int s=0;s<2;++s)if(total[s])for(auto& c:center[s])c/=float(total[s]);
    int count=0;
    for(auto& p:rig.parts)if(!p.pmxEyes.empty()){
        RigMorph shrink{"iris_001",{}},hide{"iris_002",{}};
        bool active=false;
        for(size_t i=0;i<p.pmxEyes.size();++i){
            auto v=p.vertices[i];int side=v[0]>0;
            float w=total[side]?std::clamp(p.pmxEyes[i],0.f,1.f):0.f;
            active|=w>0;
            shrink.delta.push_back({.35f*w*(center[side][0]-v[0]),.35f*w*(center[side][1]-v[1]),0});
            hide.delta.push_back({0,0,-.014f*w});
        }
        if(active){
            if(std::none_of(p.morphs.begin(),p.morphs.end(),[](const auto& m){return m.name=="iris_001";})){
                p.morphs.push_back(std::move(shrink));++count;
            }
            p.morphs.push_back(std::move(hide));++count;
        }
    }
    return count;
}

inline const char* nativeMaterial(Surface kind){
    switch(kind){
        case Surface::Face:return "m_fce";
        case Surface::Hair:return "m_hir";
        case Surface::White:case Surface::Iris:return "m_eye";
        case Surface::Glint:case Surface::Detail:case Surface::Shadow:return "m_hirco";
        default:return "m_bdy";
    }
}
inline bool translucentOverlay(const ExternalPart& p,const ExternalRig& rig){
    if(p.diffuse[3]>=.999f)return false;
    for(const auto& base:rig.parts){
        if(base.diffuse[3]<.999f)continue;
        if(p.pmxSurface==Surface::Shadow&&base.pmxSurface==Surface::Face)return true;
        if(p.pmxSurface==Surface::Hair&&base.pmxSurface==Surface::Hair&&p.vertices==base.vertices)return true;
    }
    return false;
}
}
