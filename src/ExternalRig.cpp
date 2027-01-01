#include "ExternalFbx.hpp"
#include "ExternalSourceScale.hpp"
#include "ExternalCollar.hpp"
#include "ExternalStreamer.hpp"
#include "ExternalDrapeSource.hpp"
#include "ExternalJacketHem.hpp"
#include "ExternalSole.hpp"
#include "PmxArmFit.hpp"
#include "ExternalThumbFit.hpp"
#include "ExternalFingerFit.hpp"
#include "ExternalSekaiCuff.hpp"
#include "ExternalScspPads.hpp"
#include "ExternalShoulderFit.hpp"
#include "ExternalSwing.hpp"
#include "NativeSkirtSkin.hpp"
#include "RearHairFit.hpp"
#include "ExternalHairRoots.hpp"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <set>

namespace GakuActors {
namespace {
using Names=std::map<std::string,std::string>;
Names Aliases(const std::string& profile){
    Names a;
    if(profile=="MLTD")a={{"KOSHI","Hips"},{"MUNE1","Spine"},{"MUNE2","Spine2"},{"KUBI","Neck"},{"ATAMA","Head"}};
    if(profile=="UMA"||profile=="CGSS")a={{"Hip","Hips"},{"Waist","Spine"},{"Chest","Spine2"}};
    for(std::string side:{"Left","Right"}){
        std::string lr=side=="Left"?"_L":"_R";
        auto put=[&](std::string from,std::string to){a[from+lr]=side+to;};
        if(profile=="MLTD"){
            put("MOMO","UpLeg");put("HIZA","Leg");put("ASHI","Foot");put("TSUMASAKI","ToeBase");
            put("SAKOTSU","Shoulder");put("KATA","Arm");put("UDE","ForeArm");put("TE","Hand");
        }else if(profile=="UMA"||profile=="CGSS"){
            put("Thigh","UpLeg");put("Knee","Leg");put("Ankle","Foot");put("Toe","ToeBase");
            put("Shoulder","Shoulder");put("Arm","Arm");put("Elbow","ForeArm");put("Wrist","Hand");
            put("ArmRoll","ForeArm_Roll_H");put("ShoulderRoll","Arm_Roll_H");
        }else{
            a[side+"Toe"]=side+"ToeBase";a[side+"Clavicle"]=side+"Shoulder";
            a[side+"Elbow"]=side+"ForeArm_H";a[side+"ForeArm_rot"]=side+"ForeArm_Roll_H";
            a[side+"Shoulder_rot"]=side+"Shoulder";
            for(int i=1;i<=3;i++)a[side+"Arm"+std::to_string(i)+"_rot"]=side+(i==1?"Arm":"Arm_Roll_H");
        }
        const char* fingers[]={"Thumb","Index","Middle","Ring","Pinky"};
        const char* mltd[]={"OYA","HITO","NAKA","KUSU","KO"};
        for(int i=0;i<5;i++)for(int j=1;j<=3;j++){
            auto to=std::string("Hand")+fingers[i]+std::to_string(j);
            put(std::string(mltd[i])+std::to_string(j),to);
            put(std::string(fingers[i])+"_0"+std::to_string(j),to);
            put("Iindex_01","HandIndex1");
        }
    }
    return a;
}
RigPoint Pivot(const RigMatrix& m){
    // Unity Matrix4x4 is column major. Invert the affine 3x3 including importer scale.
    double a=m[0],b=m[4],c=m[8],d=m[1],e=m[5],f=m[9],g=m[2],h=m[6],i=m[10];
    double det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
    if(!std::isfinite(det)||std::abs(det)<1e-9)throw std::runtime_error("Singular native bind pose");
    double x=-m[12]/det,y=-m[13]/det,z=-m[14]/det;
    RigPoint p{float(x*(e*i-f*h)+y*(c*h-b*i)+z*(b*f-c*e)),
               float(x*(f*g-d*i)+y*(a*i-c*g)+z*(c*d-a*f)),
               float(x*(d*h-e*g)+y*(b*g-a*h)+z*(a*e-b*d))};
    for(float v:p)if(!(std::abs(v)<20))throw std::runtime_error("Invalid target pivot");
    return p;
}
float Distance2(RigPoint a,RigPoint b){float d=0;for(int i=0;i<3;i++)d+=(a[i]-b[i])*(a[i]-b[i]);return d;}
}

// FBX is expanded to triangle corners. Partition only after joint remapping,
// preserving winding, every corner attribute and every blend shape delta.
void SplitNeckSurface(ExternalRig& rig,const RigPlan& plan){
    const size_t count=rig.parts.size();
    for(size_t i=0;i<count;++i){
        auto& src=rig.parts[i];
        auto name=src.meshName;
        for(char& c:name)c=char(std::tolower(static_cast<unsigned char>(c)));
        if(!name.starts_with("bodyskin")&&name!="body"&&name!="m_body")continue;
        auto influence=[&](int index){
            const auto& w=src.skin.at(index);
            float sum=0;
            for(int k=0;k<4;++k)if(w.weight[k]>0){
                const auto& key=plan.targets.at(w.index[k]);
                if(key=="Neck"||key=="Head")sum+=w.weight[k];
            }
            return sum;
        };
        // Avoid a bright sliver where the weight threshold sends one half
        // of a narrow neck quad through the body atlas. Only move existing
        // triangles when both long edges share geometry and UVs with the neck.
        std::set<size_t> wedges;
        if(name.starts_with("bodyskin")){
            using Corner=std::pair<RigPoint,std::array<float,2>>;
            using Edge=std::pair<Corner,Corner>;
            std::set<Edge> borders;
            std::vector<size_t> candidates;
            auto edge=[&](size_t j,int k){
                auto corner=[&](int u){
                    int i=src.triangles.at(j+u%3);
                    return Corner{src.vertices.at(i),src.uv.at(i)};
                };
                auto a=corner(k),b=corner(k+1);
                return Edge(std::minmax(a,b));
            };
            for(size_t j=0;j<src.triangles.size();j+=3){
                float weight=0,low=1;
                bool front=true;
                for(int k=0;k<3;++k){
                    int i=src.triangles.at(j+k);
                    auto v=src.vertices.at(i);
                    if(std::abs(v[0])>.030f||v[2]<-.015f||v[2]>.05f)front=false;
                    float w=influence(i);
                    weight+=w;low=std::min(low,w);
                }
                if(!front)continue;
                if(weight>1.5f)for(int k=0;k<3;++k)borders.insert(edge(j,k));
                else if(low>.05f)candidates.push_back(j);
            }
            for(size_t j:candidates)for(int k=0;k<3;++k){
                auto base=edge(j,k);
                if(borders.contains(base)||!borders.contains(edge(j,(k+1)%3))||
                   !borders.contains(edge(j,(k+2)%3)))continue;
                auto a=base.first.first,b=base.second.first,c=src.vertices.at(src.triangles[j+(k+2)%3]);
                float height=c[1]-std::max(a[1],b[1]),width2=0;
                for(int axis=0;axis<3;++axis)width2+=(a[axis]-b[axis])*(a[axis]-b[axis]);
                if(height>.01f&&height<.04f&&width2<.25f*.25f*height*height)wedges.insert(j);
            }
        }
        ExternalPart body,neck;
        for(auto* dst:{&body,&neck}){
            dst->meshName=src.meshName;
            dst->texture=src.texture;
            dst->diffuse=src.diffuse;
            for(const auto& key:src.morphs)dst->morphs.push_back({key.name,{}});
        }
        neck.neckSurface=true;
        for(size_t j=0;j<src.triangles.size();j+=3){
            float weight=0;
            for(size_t k=0;k<3;++k)weight+=influence(src.triangles.at(j+k));
            auto& dst=weight>1.5f||wedges.contains(j)?neck:body;
            for(size_t k=0;k<3;++k){
                const auto v=src.triangles.at(j+k);
                dst.triangles.push_back(static_cast<int>(dst.vertices.size()));
                dst.vertices.push_back(src.vertices.at(v));
                dst.normals.push_back(src.normals.at(v));
                dst.uv.push_back(src.uv.at(v));
                dst.appendSkin(src,v);
                for(size_t m=0;m<src.morphs.size();++m)
                    dst.morphs[m].delta.push_back(src.morphs[m].delta.at(v));
            }
        }
        if(neck.vertices.empty())continue;
        if(body.vertices.empty()){src.neckSurface=true;continue;}
        src=std::move(body);
        rig.parts.push_back(std::move(neck));
    }
}

RigPlan FitExternalRig(ExternalRig& rig,const TargetRig& target,const NativeSkirtSkin* native){
    // Keep panel membership even when fitting moves all weight to hips or legs.
    const bool legacySkart=rig.profile!="PMX";
    std::vector<std::pair<size_t,size_t>> panels;
    for(size_t i=0;i<rig.parts.size();++i){
        auto& part=rig.parts[i];
        for(size_t j=0;j<part.skin.size();++j){
            auto& w=part.skin[j];float amount=0;
            for(int k=0;k<4;++k)if(w.weight[k]>0){
                auto name=rig.bones.at(w.index[k]);
                for(auto& c:name)c=char(std::tolower((unsigned char)c));
                if(ExternalPanelName(name,legacySkart))amount+=w.weight[k];
            }
            if(amount>=.5f||part.meshName=="skirt")panels.emplace_back(i,j);
        }
    }
    const bool useNative=native&&!native->source.empty()&&!panels.empty();
    std::vector<NativeSkirtSkin::SourceCorner> sourcePanels;
    if(useNative&&rig.profile!="PMX"){
        sourcePanels.reserve(panels.size());
        for(auto [i,j]:panels)sourcePanels.push_back({rig.parts[i].vertices[j],rig.parts[i].skin[j]});
    }
    auto aliases=Aliases(rig.profile);
    // MLTD encodes rotation channels in the exported helper names.
    // Twist is not wrist flexion, even when the helper is near the hand.
    if(rig.profile=="MLTD")for(std::string side:{"Left","Right"}){
        std::string lr=side=="Left"?"_L":"_R";
        auto helper=[&](std::string bone,std::string role,std::string fallback){
            aliases[bone]=side+(target.count(side+role)?role:fallback);
        };
        helper("KATA_MD"+lr+"__twist_x50","Arm_Roll_H","Arm");
        // Seed the spatial elbow blend rather than adding a second half bend.
        aliases["HIJI"+lr+"__rot_UDE"+lr+"__z50"]=side+"ForeArm";
        helper("UDE_MD"+lr+"__rot_TE"+lr+"__x50","ForeArm_Roll_H","ForeArm");
        helper("TEKUBI"+lr+"__rot_TE"+lr+"__x100","ForeArm_Roll_H","ForeArm");
    }
    std::map<std::string,RigPoint> from,to;
    auto role=[&](const std::string& s){return aliases.count(s)?aliases.at(s):s;};
    for(auto& [name,bone]:target)to.emplace(name,Pivot(bone.bind));
    for(size_t i=0;i<rig.bones.size();++i)from.try_emplace(role(rig.bones[i]),rig.origins.at(i));
    for(auto k:{"Hips","Head","Neck","LeftArm","RightArm","LeftForeArm","RightForeArm","LeftHand","RightHand","LeftUpLeg","RightUpLeg","LeftLeg","RightLeg","LeftFoot","RightFoot","LeftToeBase","RightToeBase"}){
        if(!from.count(k)||!to.count(k))throw std::runtime_error(std::string("Missing joint: ")+k);
    }
    SourceScale::normalize(rig,from,to);
    const ExternalDrapeSource drapeSource(rig);
    // Match numbering to the actual chain, including exports numbered from the tip.
    for(std::string side:{"Left","Right"})for(std::string digit:{"Thumb","Index","Middle","Ring","Pinky"}){
        auto wrist=side+"Hand",base=wrist+digit,first=base+"1",last=base+"3";
        if(!from.count(wrist)||!from.count(first)||!from.count(last))continue;
        if(Distance2(from.at(first),from.at(wrist))>Distance2(from.at(last),from.at(wrist))){
            std::swap(from.at(first),from.at(last));
            for(auto& [name,key]:aliases){
                if(key==first)key=last;
                else if(key==last)key=first;
            }
        }
    }
    auto sign=[](float v){if(std::abs(v)<.001f)throw std::runtime_error("Ambiguous rest axes");return v>0?1:-1;};
    auto direction=[&](const auto& joints,const std::string& limb){return sign(joints.at("Left"+limb)[0]-joints.at("Right"+limb)[0]);};
    rig.x=direction(from,"Hand")*direction(to,"Hand");
    for(auto limb:{"Arm","UpLeg","Foot"})if(direction(from,limb)*direction(to,limb)!=rig.x)throw std::runtime_error("Crossed left/right bind");
    auto forward=[&](auto& joints,std::string side){return sign(joints.at(side+"ToeBase")[2]-joints.at(side+"Foot")[2]);};
    rig.z=forward(from,"Left")*forward(to,"Left");
    if(forward(from,"Right")*forward(to,"Right")!=rig.z)throw std::runtime_error("Inconsistent toe orientation");
    auto align=[&](RigPoint p){p[0]*=rig.x;p[2]*=rig.z;return p;};
    for(auto& [name,p]:from)p=align(p);
    // Piecewise fit avoids different offsets at seams shared by face, hair and clothing.
    std::vector<std::pair<RigPoint,RigPoint>> anchors;
    for(auto k:{"LeftFoot","LeftLeg","Hips","LeftArm","Head"}){
        if(!anchors.empty()&&(from.at(k)[1]<=anchors.back().first[1]||to.at(k)[1]<=anchors.back().second[1]))throw std::runtime_error("Invalid vertical bind order");
        anchors.emplace_back(from.at(k),to.at(k));
    }
    // Stop vertical/depth fitting at the shoulder. A second translation at
    // Head stretches the throat and moves rigid face and hair away from it.
    // Keep the carrier's actual bind matrices for animation and eye tracking.
    const auto head=from.at("Head");
    float neckSpan=head[1]-from.at("Neck")[1];
    auto fit=[&](RigPoint p,float headWeight=0.f){
        auto v=align(p);
        auto rest=v;
        size_t j=1;while(j+1<anchors.size()&&v[1]>anchors[j].first[1])j++;
        auto [lo,a]=anchors[j-1];auto [hi,b]=anchors[j];
        float t=std::clamp((v[1]-lo[1])/(hi[1]-lo[1]),0.f,1.f);
        float leg=std::clamp((from.at("Hips")[1]-v[1])/.15f,0.f,1.f);
        float arm=std::clamp((std::abs(v[0])-.09f)/.12f,0.f,1.f)*std::clamp((v[1]-from.at("Hips")[1])/.16f,0.f,1.f);
        auto side=v[0]<0?"Left":"Right";
        auto offset=[&](std::string key){return to.at(side+key)[0]-from.at(side+key)[0];};
        float upper=std::clamp((std::abs(v[0])-std::abs(from.at(std::string(side)+"Arm")[0]))/std::max(.01f,std::abs(from.at(std::string(side)+"ForeArm")[0]-from.at(std::string(side)+"Arm")[0])),0.f,1.f);
        float lower=std::clamp((std::abs(v[0])-std::abs(from.at(std::string(side)+"ForeArm")[0]))/std::max(.01f,std::abs(from.at(std::string(side)+"Hand")[0]-from.at(std::string(side)+"ForeArm")[0])),0.f,1.f);
        // Preserve the full shoulder span. Blend back to the carrier on
        // the upper arm only, so the forearm, hand and props stay aligned.
        if(j+1==anchors.size()){
            // The arm-length blend must not rescale head attachments. Fade
            // out the carrier's reach from shoulder to head, keeping the
            // original shoulder envelope and all mixed weights continuous.
            float blend=1;
            if(rig.profile=="PMX"&&headWeight>0&&neckSpan>.001f){
                float h=std::clamp((rest[1]-from.at("Neck")[1])/neckSpan,0.f,1.f);
                blend-=headWeight*h*h*(3-2*h);
            }
            t*=upper*blend;
            arm*=blend;
        }
        for(int c=1;c<3;c++)v[c]+=(1-t)*(a[c]-lo[c])+t*(b[c]-hi[c]);
        float torso=std::clamp((v[1]-to.at("Hips")[1])/(to.at("LeftArm")[1]-to.at("Hips")[1]),0.f,1.f);
        v[0]+=arm*((1-torso)*(1-upper)*offset("Arm")+(upper-lower)*offset("ForeArm")+lower*offset("Hand"));
        v[0]+=leg*std::clamp(std::abs(v[0])/.06f,0.f,1.f)*((1-t)*(a[0]-lo[0])+t*(b[0]-hi[0]))*(v[0]<0?1.f:-1.f);
        if(headWeight>0&&neckSpan>.025f&&neckSpan<.16f&&rest[1]>head[1]-neckSpan){
            auto ease=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);};
            float rigid=headWeight*ease((rest[1]-head[1]+neckSpan)/(.55f*neckSpan))*
                        ease((.18f-std::abs(rest[0]))/.07f);
            v[0]=std::lerp(v[0],rest[0],rigid);
        }
        return v;
    };
    // PMX heels often put the ankle well above the carrier ankle. Estimate
    // the floor from both authored feet before fitting, never from props.
    float heelLift=0;
    bool platform=false;
    const float ankleY=from.at("LeftFoot")[1];
    const float shinLength=from.at("LeftLeg")[1]-ankleY;
    if(rig.profile=="PMX"&&shinLength>.2f){
        float floor[2]{ankleY,ankleY};
        int count[2]{};
        ExternalSole sole[2];
        for(const auto& p:rig.parts)if(p.attachment==ExternalPart::Attachment::None)
            for(size_t j=0;j<p.skin.size();++j){
                const auto& w=p.skin[j];
                float foot[2]{},toe[2]{};
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    const auto& bone=rig.bones.at(w.index[k]);
                    if(bone=="LeftFoot"||bone=="LeftToeBase")foot[0]+=w.weight[k];
                    if(bone=="RightFoot"||bone=="RightToeBase")foot[1]+=w.weight[k];
                    if(bone=="LeftToeBase")toe[0]+=w.weight[k];
                    if(bone=="RightToeBase")toe[1]+=w.weight[k];
                }
                for(int side=0;side<2;++side)if(foot[side]>.7f){
                    ++count[side];
                    floor[side]=std::min(floor[side],p.vertices.at(j)[1]);
                    sole[side].samples.push_back({p.vertices.at(j),toe[side]>.5f*foot[side]});
                }
            }
        const float height=to.at("LeftFoot")[1];
        float lift=ankleY-.5f*(floor[0]+floor[1])-height;
        platform=lift>=.6f*height&&lift<.9f*height&&lift<.25f*shinLength&&
                 sole[0].supported(floor[0],height)&&sole[1].supported(floor[1],height);
        if(count[0]>=12&&count[1]>=12&&std::abs(floor[0]-floor[1])<.005f&&
           height>.04f&&height<.18f&&std::abs(lift)>.002f&&(std::abs(lift)<.6f*height||platform))
            heelLift=lift;
    }
    PmxArmFit arms(rig,from,to);
    // Fit wrist-relative pivots before native flexion. The transform translation
    // is blended by the same skin weights as the mesh, including at the palm.
    std::vector<RigPoint> jointOffsets(rig.bones.size());
    for(size_t i=0;i<rig.bones.size();++i){
        const auto key=role(rig.bones[i]);
        if(!(key.starts_with("LeftHand")||key.starts_with("RightHand")) ||
           key.back()<'1'||key.back()>'3'||!to.count(key))continue;
        auto p=fit(rig.origins[i]);
        if(Distance2(p,to.at(key))>.06f*.06f)continue;
        for(int c=0;c<3;c++)jointOffsets[i][c]=to.at(key)[c]-p[c];
    }
    // CGSS and UMA flex and splays the digits in bind pose. Interpolate the
    // rest-space displacement along and across the four finger chains.
    // Using animation weights here can invert short edges at the PIP/DIP.
    struct Rail { RigPoint p[3],offset[3]; };
    std::array<std::vector<Rail>,2> rails;
    const bool distalRails=rig.profile=="SCSP";
    if(distalRails||rig.profile=="CGSS"||rig.profile=="UMA"||rig.profile=="MLTD")for(int side=0;side<2;side++){
        auto hand=std::string(side?"RightHand":"LeftHand");
        for(auto digit:{"Pinky","Ring","Middle","Index"}){
            Rail rail{};
            bool valid=true;
            for(int j=0;j<3;j++){
                auto name=hand+digit+std::to_string(j+1);
                if(!from.count(name)||!to.count(name)){valid=false;break;}
                auto p=fit(align(from.at(name)));
                if(j&&std::abs(p[0])-std::abs(rail.p[j-1][0])<.006f){valid=false;break;}
                rail.p[j]=p;
                for(int c=0;c<3;c++)rail.offset[j][c]=to.at(name)[c]-p[c];
            }
            if(valid)rails[side].push_back(rail);
        }
    }
    const bool completeRails=rails[0].size()==4&&rails[1].size()==4;
    const bool useRails=completeRails&&!distalRails;
    auto fitHand=[&](RigPoint& v){
        auto& rows=rails[v[0]>0];
        if(!completeRails)return false;
        float x=std::abs(v[0]);
        std::array<std::pair<float,RigPoint>,4> section;
        for(int i=0;i<4;i++){
            auto& r=rows[i];
            int j=x>std::abs(r.p[1][0]);
            auto x0=std::abs(r.p[j][0]),x1=std::abs(r.p[j+1][0]);
            float t=std::clamp((x-x0)/(x1-x0),0.f,1.f);
            float fade=std::clamp(1.f+(x-std::abs(r.p[0][0]))/.048f,0.f,1.f);
            section[i].first=std::lerp(r.p[j][2],r.p[j+1][2],t);
            for(int c=0;c<3;c++)section[i].second[c]=fade*std::lerp(r.offset[j][c],r.offset[j+1][c],t);
        }
        std::sort(section.begin(),section.end());
        int i=0;
        while(i<2&&v[2]>section[i+1].first)i++;
        float w=std::clamp((v[2]-section[i].first)/std::max(.001f,section[i+1].first-section[i].first),0.f,1.f);
        for(int c=0;c<3;c++)v[c]+=std::lerp(section[i].second[c],section[i+1].second[c],w);
        return true;
    };

    std::map<std::string,ThumbBind> thumbBinds;
    // The arm solver already rotates PMX phalanges. Do not apply a
    // second correction to models using a separate hand fit.
    if(!useRails&&arms.frames.empty())for(std::string base:{"LeftHandThumb","RightHandThumb"}){
        auto a=base+"2",b=base+"3";
        if(!from.count(a)||!from.count(b)||!to.count(a)||!to.count(b))continue;
        auto u=fit(align(from.at(a))),v=fit(align(from.at(b)));
        if(Distance2(u,to.at(a))>.06f*.06f||Distance2(v,to.at(b))>.06f*.06f)continue;
        thumbBinds.emplace(base,ThumbBind(u,v,to.at(a),to.at(b)));
    }
    RigPlan plan;
    plan.fingerRails=useRails;
    std::vector<size_t> usage(rig.bones.size());
    for(auto& part:rig.parts)for(auto& w:part.skin)
        for(int k=0;k<4;k++)if(w.weight[k]>0)++usage.at(w.index[k]);
    // Some exports reverse the entire normal field. Require agreement between
    // broad surfaces on both lateral and depth axes. Small internal surfaces
    // (e.g. the mouth cavity) should never drive an independent reversal.
    size_t inward=0,outward=0,cornerCount=0,inwardCorners=0,outwardCorners=0;
    for(const auto& part:rig.parts)cornerCount+=part.vertices.size();
    for(const auto& part:rig.parts){
        const auto n=part.vertices.size();
        if(part.normals.size()!=n)throw std::runtime_error("Normal count mismatch");
        if(n<1200 || n*20<cornerCount)continue;
        int vote=0;
        for(int axis:{0,2}){
            double center=0,mean=0;
            for(size_t i=0;i<n;++i){center+=part.vertices[i][axis];mean+=part.normals[i][axis];}
            center/=n;mean/=n;
            double sum=0,total=0;
            for(size_t i=0;i<n;++i){
                double d=(part.vertices[i][axis]-center)*(part.normals[i][axis]-mean);
                sum+=d;total+=std::abs(d);
            }
            if(total>1e-6 && std::abs(sum)>.15*total)vote+=sum>0?1:-1;
        }
        if(vote==2){++outward;outwardCorners+=n;}
        if(vote==-2){++inward;inwardCorners+=n;}
    }
    // A large inward-facing lining can disagree with all outer surfaces.
    // Require a strong majority by both part count and corner count before
    // overriding a dissenting part. Never invert an individual lining.
    const bool consensus=rig.profile!="PMX"&&inward>=3*outward&&inwardCorners>=3*outwardCorners;
    plan.invertedNormals=inward>=2 && (outward==0||consensus);
    bool skirtChain=false;
    for(auto& [name,q]:to)if(name.ends_with("_S")&&name.find("Skirt")!=std::string::npos)skirtChain=true;
    // Follow the authored hierarchy along a strand instead of snapping every
    // successive segment independently to the closest point on a different lock.
    std::map<std::string,size_t> sourceIndex;
    for(size_t i=0;i<rig.bones.size();++i)sourceIndex.try_emplace(rig.bones[i],i);
    const auto collar=RearCollarBindings(rig,usage,sourceIndex,to,role,fit);
    auto chainName=[](const std::string& name){
        auto pos=name.find_last_of("0123456789");
        return pos==std::string::npos?name:name.substr(0,pos);
    };
    auto level=[](const std::string& name){
        auto pos=name.find_last_of("0123456789");
        return pos==std::string::npos?0:name[pos]-'0';
    };
    std::vector<int> remap(rig.bones.size());
    std::map<size_t,std::string> armpit;
    // Raw exports still carry the auxiliary drivers previously folded by
    // limb_fit.py and repair.py. Resolve only weighted, named channels;
    // never substitute an auxiliary pivot for a primary rest joint.
    if(rig.profile=="MLTD"){
        aliases["KUBI_RT__twist_x0"]="Neck";
        for(std::string side:{"Left","Right"}){
            std::string lr=side=="Left"?"_L":"_R";
            aliases["KATA_RT"+lr+"__twist_x0"]=side+"Arm";
            // Thigh twist pivots may lie closer to the knee than to the
            // hip. A nearest-joint fallback makes them bend with the shin.
            aliases["MOMO_RT"+lr+"__twist_x0"]=side+"UpLeg";
            aliases["MOMO_MD"+lr+"__twist_x50"]=side+(to.count(side+"UpLeg_Roll_H")?"UpLeg_Roll_H":"UpLeg");
            if(!to.count(side+"Shoulder"))continue;
            aliases["SAKOTSU_RT"+lr+"__const_KATA"+lr+"__rot_SAKOTSU"+lr+"__x0"]=side+"Shoulder";
            auto name="WAKI"+lr+"__slerp_KATA"+lr+"__i30_x0";
            aliases[name]=side+"Shoulder";
            for(size_t i=0;i<rig.bones.size();++i)
                if(usage[i]&&rig.bones[i]==name)armpit.emplace(i,side+"Arm");
        }
        for(size_t i=0;i<rig.parents.size()&&i<rig.bones.size();++i){
            const auto& name=rig.bones[i];
            if(!usage[i]||name.find("__twist_")==name.npos||aliases.contains(name)||to.contains(name))continue;
            const auto& parent=rig.parents[i];
            auto joint=LimbAttachments::twist(name,parent,role(parent),to);
            if(!joint.empty())aliases.emplace(name,joint);
        }
    }
    if((rig.profile=="UMA"||rig.profile=="CGSS")&&to.count("Spine2")){
        for(size_t i=0;i<rig.parents.size();++i){
            auto& name=rig.bones.at(i);
            if(!name.starts_with("Sp_Ch_")||name.find("Bust")!=name.npos)continue;
            auto parent=rig.parents[i];
            for(int depth=0;depth<32;++depth){
                if(parent=="Chest"){aliases[name]="Spine2";break;}
                auto it=sourceIndex.find(parent);
                if(it==sourceIndex.end()||it->second>=rig.parents.size())break;
                parent=rig.parents[it->second];
            }
        }
    }
    std::map<std::string,int> unique;
    std::set<std::string> torsoDecorations;
    const LimbAttachments limbs(rig,sourceIndex,to,role,usage);
    std::vector<std::pair<int,size_t>> order;
    for(size_t i=0;i<rig.bones.size();++i){
        int depth=0;size_t j=i;
        while(j<rig.parents.size() && depth<32){
            auto it=sourceIndex.find(rig.parents[j]);
            if(it==sourceIndex.end() || it->second==j)break;
            ++depth;j=it->second;
        }
        order.emplace_back(depth,i);
    }
    std::sort(order.begin(),order.end());
    for(auto [depth,i]:order){
        auto previousFallback=plan.fallback;
        auto key=role(rig.bones[i]);auto p=fit(rig.origins[i]);
        if(collar[i])key="Spine2";
        auto lower=key;for(char& c:lower)c=char(std::tolower((unsigned char)c));
        auto has=[&](const char* s){return lower.find(s)!=std::string::npos;};
        // The common scalp is rigid. Its children, not their shared pivot,
        // carry strand motion. A swinging cap exposes the skull on every turn.
        if(lower=="hair"||lower=="hair_root"||lower=="hair_gp"||lower=="hair_bonegp")key="Head";
        if(lower=="skirt_gp"||lower=="skirt_root")key="Hips";
        if(!to.count(key)&&lower.starts_with("forearm_bow_")){
            auto driver=ForearmBowBinding(rig,i,sourceIndex,to);
            if(!driver.empty())key=driver;
        }
        if(!to.count(key)&&(lower.starts_with("streamer_")||
                (i<rig.parents.size()&&rig.parents[i].starts_with("Streamer_")))){
            auto driver=WaistStreamerBinding(rig,i,sourceIndex,to,fit);
            if(!driver.empty()){
                key=driver;
                if(key.ends_with("_S")){plan.secondary[rig.bones[i]]=key;plan.dynamic++;}
            }
        }
        // Source limb ancestry outranks the general chest/waist ribbon
        // heuristic. A cuff can be closer to the chest than to the elbow.
        if(!to.count(key)&&has("ribbon")&&!has("hair")&&!has("tail")&&!has("mantle")){
            auto anchor=limbs.anchor(rig,i,sourceIndex,to,role,plan.secondary,key);
            if(anchor.ends_with("Arm"))key=anchor;
        }
        // Keep thigh/knee bows on their limb. A waist ribbon cannot use
        // the same driver as a hair ornament or a sleeve.
        // Skirt ribbons follow the panel's Swing chain, including on older
        // imports missing an unweighted intermediate joint. Keep the arm
        // ancestry check above and leave separate apron/waist bows alone.
        const bool ribbonAccessory=has("ribbon")&&!has("skirt");
        if(!to.count(key)&&!has("hair")&&(ribbonAccessory||has("mantle")||has("tail"))){
            const std::string side=p[0]<0?"Left":"Right";
            if(has("mantle")&&std::abs(p[0])>.14f){
                key=side+"Arm";
                // Sleeve1 is rigid on the roll helper. Bind the loose
                // portion to the nearest moving ribbon on the same arm.
                float best=.135f*.135f;
                for(auto& [name,q]:to){
                    if(!name.starts_with(side+"Arm")||!name.ends_with("Ribbon1_S"))continue;
                    float d=Distance2(p,q);
                    if(d<best){key=name;best=d;}
                }
                if(key.ends_with("_S")){plan.secondary[rig.bones[i]]=key;plan.dynamic++;}
            }
            else if(has("sp_th_"))key=side+"UpLeg";
            else if(has("sp_kn_"))key=side+"Leg";
            else{
                bool high=p[1]>to.at("Neck")[1],waist=p[1]<to.at("Hips")[1]+.16f;
                key=high?"Head":waist?"Hips":"Spine2";
                float best=high?.11f*.11f:.18f*.18f;
                for(auto& [name,q]:to){
                    if(!name.ends_with("_S")||q[0]*p[0]<-.0005f)continue;
                    if(name.find(high?"HairTassel":waist?"Cloth":"BackRibbon")==std::string::npos)continue;
                    if(!high&&p[2]*q[2]<-.0005f)continue;
                    float d=Distance2(p,q);
                    if(d<best){key=name;best=d;}
                }
                if(key.ends_with("_S")){plan.secondary[rig.bones[i]]=key;plan.dynamic++;}
            }
        }
        if(!to.count(key)){
            bool hair=has("hair");bool cloth=ExternalPanelName(lower,legacySkart);bool bust=has("bust")||has("opai");
            if(hair||cloth||bust){
                float best=bust?.14f*.14f:.55f*.55f;
                std::string prior;
                auto ancestor=i;
                for(int step=0;step<32 && ancestor<rig.parents.size();++step){
                    const auto& parent=rig.parents[ancestor];
                    if(auto bound=plan.secondary.find(parent);bound!=plan.secondary.end()){
                        prior=bound->second;break;
                    }
                    auto idx=sourceIndex.find(parent);
                    if(idx==sourceIndex.end()||idx->second==ancestor)break;
                    ancestor=idx->second;
                }
                std::string match;
                for(auto& [name,q]:to){
                    if(!name.ends_with("_S")||name.find(hair?"Hair":cloth?(skirtChain?"Skirt":"Jacket"):"Bust")==std::string::npos)continue;
                    if(q[0]*p[0]<-.0005f)continue;
                    float d=Distance2(p,q);
                    if(!bust){
                        if(hair){
                            const bool front=has("front")||has("mae");
                            const bool back=has("back")||has("ushiro");
                            if((front&&name.find("Back")!=std::string::npos)||
                               (back&&name.find("Front")!=std::string::npos))continue;
                        }
                        if(!prior.empty()){
                            if(chainName(prior)!=chainName(name))d+=.009f;
                            else if(level(name)<level(prior))continue;
                            else if(level(name)==level(prior))d+=.0016f;
                        }
                        if((p[2]-to.at(hair?"Head":"Hips")[2])*(q[2]-to.at(hair?"Head":"Hips")[2])<-.001f)d+=.0064f;
                    }
                    if(d<best){best=d;match=name;}
                }
                // A long strand can outgrow the carrier's search radius.
                // Keep its last compatible Swing driver instead of pinning
                // the tip to Head. The per-vertex lever limits still apply.
                if(match.empty()&&hair&&prior.ends_with("_S")&&prior.find("Hair")!=prior.npos)
                    match=prior;
                // A floor-length panel can extend past the carrier hem. Only
                // continue its mapped ancestor on the same side, below it.
                // Some carriers offer jacket rows instead of a skirt chain.
                if(match.empty()&&cloth&&(skirtChain||(!useNative&&legacySkart))&&prior.ends_with("_S")&&
                   prior.find(skirtChain?"Skirt":"Jacket")!=prior.npos&&p[1]<to.at(prior)[1]&&
                   p[0]*to.at(prior)[0]>=-.0005f)
                    match=prior;
                if(!match.empty()){
                    key=match;plan.dynamic++;
                    if(!bust)plan.secondary[rig.bones[i]]=key;
                }
            }
            if(!to.count(key)){
                plan.fallback++;
                const bool headPart=hair||has("eye")||has("mouth")||has("chin")||has("tongue")||
                    has("nose")||has("face")||has("tooth")||has("cheek")||has("ear");
                if(headPart||p[1]>=to.at("Neck")[1])key="Head";
                else if(bust)key="Spine2";
                else if(cloth||has("tail"))key="Hips";
                else{
                    float best=1e6f;key="Hips";
                    for(auto k:{"Hips","Spine","Spine1","Spine2","LeftArm","RightArm","LeftForeArm","RightForeArm","LeftHand","RightHand","LeftUpLeg","RightUpLeg","LeftLeg","RightLeg","LeftFoot","RightFoot"}){
                        if(!to.count(k))continue;
                        auto d=Distance2(p,to.at(k));if(d<best){best=d;key=k;}
                    }
                    const bool leg=key.ends_with("Leg")||key.ends_with("Foot");
                    if(leg||key.ends_with("Arm")||key.ends_with("Hand")||
                       (i<rig.parents.size()&&torsoDecorations.contains(rig.parents[i]))){
                        auto anchor=TorsoDecorationBinding(rig,i,sourceIndex,to,role);
                        if(!anchor.empty()){
                            key=anchor;
                            torsoDecorations.insert(rig.bones[i]);
                            plan.fallback=previousFallback;
                        }
                    }
                    if(leg&&plan.fallback!=previousFallback){
                        auto driver=WaistOrnamentBinding(rig,i,sourceIndex,to,fit);
                        if(driver.empty())driver=DetachedWaistBinding(rig,i,sourceIndex,to,role,fit);
                        if(!driver.empty()){
                            key=driver;
                            plan.fallback=previousFallback;
                            if(key.ends_with("_S")){plan.secondary[rig.bones[i]]=key;plan.dynamic++;}
                        }
                    }
                }
                if(key.ends_with("Arm")&&plan.fallback!=previousFallback){
                    auto anchor=DetachedCollarBinding(rig,i,sourceIndex,to,role,fit);
                    if(!anchor.empty()){key=anchor;plan.fallback=previousFallback;}
                }
                if(!headPart&&!cloth&&!bust&&!has("tail")&&plan.fallback!=previousFallback){
                    auto anchor=limbs.anchor(rig,i,sourceIndex,to,role,plan.secondary,key);
                    if(!anchor.empty()){key=anchor;plan.fallback=previousFallback;}
                }
            }
        }
        if(usage[i]){
            const char* method=plan.fallback!=previousFallback?"fallback":
                key.ends_with("_S")?"swing":key==rig.bones[i]?"direct":
                aliases.count(rig.bones[i])?"alias":"anchor";
            plan.bindings.push_back({rig.bones[i],i<rig.parents.size()?rig.parents[i]:"",
                                     key,method,usage[i]});
        }
        auto [it,inserted]=unique.emplace(key,int(unique.size()));
        if(inserted){plan.bones.push_back(target.at(key));plan.targets.push_back(key);}
        remap[i]=it->second;
    }
    if(rig.profile=="PMX")plan.pmxMap=remap;
    ExternalSwing swing(target,to,plan,unique,rig.profile,!useNative&&std::any_of(plan.targets.begin(),plan.targets.end(),
        [](auto& name){return name.find("Skirt")!=std::string::npos;}));
    // Preserve each authored rotation radius before several source bones
    // collapse onto a single carrier bone. Never amplify a short root.
    std::map<size_t,std::pair<RigPoint,RigPoint>> hairAxes;
    for(size_t i=0;i<remap.size();++i){
        auto& key=plan.targets.at(remap[i]);
        if(key.ends_with("_S")&&key.find("Hair")!=std::string::npos)
            hairAxes.emplace(i,std::make_pair(fit(rig.origins[i]),to.at(key)));
    }
    // Material cuts duplicate skin corners. Resolve each coincident arm
    // group once, retaining independent UVs and hard edges.
    const auto handSeams=FingerFit::scspHandSeams(rig);
    struct Cut {RigWeight* skin;RigPoint *position,*normal;};
    std::map<std::array<int,3>,std::vector<Cut>> cuts;
    std::set<const ExternalPart*> pinned;
    std::vector<std::vector<RigPoint>> handRest;
    std::map<std::string,std::map<int,float>> skirtTargets;
    for(auto& part:rig.parts){
        if(rig.profile=="UMA"||rig.profile=="CGSS"){
            auto& rest=handRest.emplace_back();
            if(std::any_of(part.skin.begin(),part.skin.end(),[&](const RigWeight& w){
                return plan.targets.at(remap.at(w.index[0])).find("Hand")!=std::string::npos;
            })){
                rest.reserve(part.vertices.size());
                for(auto p:part.vertices)rest.push_back(align(p));
            }
        }
        if(part.vertices.size()!=part.skin.size())throw std::runtime_error("Weight count mismatch");
        plan.vertices+=part.vertices.size();plan.morphs+=part.morphs.size();
        for(size_t i=0;i<part.vertices.size();++i){
            auto& v=part.vertices[i];
            auto& w=part.skin[i];
            auto& dominant=plan.targets.at(remap.at(w.index[std::max_element(w.weight,w.weight+4)-w.weight]));
            // Several source clusters may merge into the same shoulder.
            // Select seam candidates before fitting, decide after merging.
            bool candidate=false;
            for(int k=0;k<4;k++)if(w.weight[k]>0){
                auto& key=plan.targets.at(remap.at(w.index[k]));
                candidate|=key.find("Arm")!=key.npos||key.find("Hand")!=key.npos||
                           key.find("Shoulder")!=key.npos;
            }
            if(candidate){
                std::array<int,3> loc{};
                for(int c=0;c<3;c++)loc[c]=int(std::round(part.vertices[i][c]*10000));
                cuts[loc].push_back({&w,&v,&part.normals.at(i)});
            }
            if(part.attachment!=ExternalPart::Attachment::None){
                // Preserve rigid geometry. Limb-dependent fitting bends long props.
                v=align(v);
                if(part.attachment==ExternalPart::Attachment::Wings){
                    auto pivot=rig.origins.at(w.index[0]);
                    auto mapped=fit(pivot),original=align(pivot);
                    for(int c=0;c<3;++c)v[c]+=mapped[c]-original[c];
                }
                continue;
            }
            auto original=align(v);
            float headWeight=0;
            for(int k=0;k<4;++k)if(w.weight[k]>0&&plan.targets.at(remap.at(w.index[k]))=="Head")
                headWeight+=w.weight[k];
            if(part.pmxHead.size()==part.vertices.size())
                headWeight=std::max(headWeight,part.pmxHead[i].mass);
            v=fit(v,std::min(headWeight,1.f));
            if(heelLift!=0&&original[1]<ankleY+shinLength){
                float legWeight=0;
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    const auto& bone=plan.targets.at(remap.at(w.index[k]));
                    if(bone.ends_with("Foot")||bone.ends_with("ToeBase")||
                       bone=="LeftLeg"||bone=="RightLeg")legWeight+=w.weight[k];
                }
                // Translate the whole shoe, then blend out up to the knee.
                float t=std::clamp((original[1]-ankleY)/shinLength,0.f,1.f);
                v[1]+=heelLift*(1-t*t*(3-2*t))*std::min(1.f,legWeight/.7f);
            }
            if(!arms.frames.empty()&&candidate&&arms.apply(part,i,original,v,align))continue;
            if(useRails&&dominant.find("Hand")!=std::string::npos&&dominant.find("Thumb")==std::string::npos&&fitHand(v))continue;
            auto before=v;
            for(int j=0;j<4;j++)if(w.weight[j]>0){
                auto& d=jointOffsets.at(w.index[j]);
                for(int c=0;c<3;c++)v[c]+=w.weight[j]*d[c];
            }
            // Blend the four-finger rail into the legacy fitting only beyond
            // the web. The proximal anchor must keep following the palm.
            if(distalRails&&completeRails&&dominant.find("Hand")!=std::string::npos&&
               dominant.find("Thumb")==std::string::npos&&dominant.back()>='1'&&dominant.back()<='3'){
                auto& rows=rails[before[0]>0];
                float t=1;
                for(auto& row:rows){
                    float x=std::abs(row.p[0][0]);
                    t=std::min(t,(std::abs(before[0])-x)/(std::abs(row.p[1][0])-x));
                }
                if(t>.35f){
                    auto rail=before;
                    fitHand(rail);
                    float fade=std::clamp((t-.35f)/.45f,0.f,1.f);
                    for(int c=0;c<3;++c)v[c]=std::lerp(v[c],rail[c],fade);
                }
            }
            if(!thumbBinds.empty()&&dominant.find("HandThumb")!=std::string::npos){
                auto base=dominant.substr(0,dominant.size()-1);
                auto it=thumbBinds.find(base);if(it==thumbBinds.end())continue;
                float mass=0,distal=0;
                for(int j=0;j<4;++j)if(w.weight[j]>0){
                    auto key=role(rig.bones.at(w.index[j]));
                    if(key==base+"3")distal+=w.weight[j];
                    if(key==base+"1"||key==base+"2"||key==base+"3")mass+=w.weight[j];
                }
                if(mass>.99999f)it->second.apply(v,before,distal);
            }
        }
        for(auto& v:part.normals){
            v=align(v);
            if(plan.invertedNormals)for(auto& c:v)c=-c;
        }
        // Keep the Unity front face consistent with the authored normals, including mirrored nodes.
        for(size_t j=0;j<part.triangles.size();j+=3){
            auto a=part.vertices[j],b=part.vertices[j+1],c=part.vertices[j+2];
            float dot=0;
            for(int k=0;k<3;k++){
                int x=(k+1)%3,y=(k+2)%3;
                dot+=((b[x]-a[x])*(c[y]-a[y])-(b[y]-a[y])*(c[x]-a[x]))*
                    (part.normals[j][k]+part.normals[j+1][k]+part.normals[j+2][k]);
            }
            if(dot<0)std::swap(part.triangles[j+1],part.triangles[j+2]);
        }
        for(auto& morph:part.morphs)for(auto& delta:morph.delta)delta=align(delta);

        // A rigid hair mesh has no authored strand drive. Do not transfer
        // it onto the chest just because it extends behind the shoulders.
        auto meshLabel=part.meshName;
        for(char& c:meshLabel)c=char(std::tolower((unsigned char)c));
        bool pinHair=rig.fixedHair;
        const bool strandMesh=meshLabel.find("hair")!=std::string::npos||meshLabel=="inback";
        if(strandMesh){
            bool animated=false;
            for(auto& weights:part.skin)for(int j=0;j<4;j++)
                if(weights.weight[j]>0&&hairAxes.count(weights.index[j]))animated=true;
            pinHair|=!animated;
            if(pinHair)pinned.insert(&part);
        }
        for(size_t vertex=0;vertex<part.skin.size();++vertex){
            auto& w=part.skin[vertex];
            auto sourceWeights=w;
            std::array<std::pair<float,int>,9> combined{};
            size_t n=0;
            auto merge=[&](int id,float amount){
                if(amount<=0)return;
                size_t l=0;
                while(l<n&&combined[l].second!=id)l++;
                if(l==n)n++;
                combined[l].first+=amount;combined[l].second=id;
            };
            for(int k=0;k<4;k++)if(w.weight[k]>0){
                float mass=w.weight[k];
                if(platform&&heelLift>0&&part.attachment==ExternalPart::Attachment::None){
                    const auto& driver=plan.targets.at(remap.at(w.index[k]));
                    if(driver=="LeftFoot"||driver=="RightFoot"){
                        float share=ExternalSole::shinShare(part.vertices[vertex][1],to.at(driver)[1],heelLift);
                        merge(unique.at(driver=="LeftFoot"?"LeftLeg":"RightLeg"),mass*share);
                        mass*=1-share;
                    }
                }
                if(auto a=armpit.find(w.index[k]);a!=armpit.end()){
                    merge(unique.at(a->second),mass*.3f);
                    mass*=.7f;
                }
                if(auto h=hairAxes.find(w.index[k]);h!=hairAxes.end()){
                    auto& v=part.vertices[vertex];
                    float src=Distance2(v,h->second.first),dst=Distance2(v,h->second.second);
                    if(dst>src&&dst>1.e-6f){
                        float keep=mass*std::sqrt(src/dst);
                        merge(unique.at("Head"),mass-keep);
                        mass=keep;
                    }
                }
                merge(remap.at(w.index[k]),mass);
            }
            std::sort(combined.begin(),combined.begin()+n,std::greater<>());
            float total=0;
            for(int k=0;k<4;k++){w.weight[k]=combined[k].first;w.index[k]=combined[k].second;total+=w.weight[k];}
            float full=total;
            for(size_t j=4;j<n;++j)full+=combined[j].first;
            if(std::abs(full-1)>.0001f)throw std::runtime_error("Invalid normalized weights");
            if(n>4)for(auto& value:w.weight)value/=total;
            if(part.attachment==ExternalPart::Attachment::None)swing.fit(part.vertices[vertex],w,pinHair,strandMesh);
            // Ring interpolation replaces the nearest pivot. Record which
            // native bones actually carry this source panel after the fit.
            if(!useNative)for(int j=0;j<4;j++)if(sourceWeights.weight[j]>0){
                auto id=sourceWeights.index[j];
                if(plan.targets[remap[id]].find("Skirt")==std::string::npos)continue;
                for(int k=0;k<4;k++)if(w.weight[k]>0&&plan.targets[w.index[k]].find("Skirt")!=std::string::npos)
                    skirtTargets[rig.bones[id]][w.index[k]]+=sourceWeights.weight[j]*w.weight[k];
            }
        }
    }
    if(!useNative&&!skirtChain)
        ExternalJacketHem{}.fit(rig,plan,target,to,unique,panels,!drapeSource.links.empty());
    // Fit a chain of overlapping collision sections to the imported torso.
    // Project the contact response into carrier-local skin weights. Do not
    // mutate the native actor's shared Swing collision lists.
    if(unique.count("Spine2")&&to.count("LeftArm")&&to.count("LeftUpLeg")){
        auto shoulder=to.at("LeftArm"),hip=to.at("LeftUpLeg"),chest=to.at("Spine2");
        float height=shoulder[1]-hip[1],width=std::abs(shoulder[0]);
        if(height>.15f&&width>.04f){
            auto smooth=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);};
            auto blend=[](RigWeight& w,int bone,float t){
                if(t<=0)return;
                std::array<std::pair<float,int>,5> slots{};
                int slot=4;
                for(int j=0;j<4;j++){
                    slots[j]={w.weight[j]*(1-t),w.index[j]};
                    if(w.index[j]==bone)slot=j;
                }
                slots[slot].second=bone;
                slots[slot].first+=t;
                std::sort(slots.rbegin(),slots.rend());
                float sum=0;for(int j=0;j<4;j++)sum+=slots[j].first;
                for(int j=0;j<4;j++){w.weight[j]=slots[j].first/sum;w.index[j]=slots[j].second;}
            };
            // Estimate both sides of the dressed torso in carrier space.
            // Ownership survives mesh renaming and shared body/cloth atlases.
            auto strands=[](const ExternalPart& part){
                auto label=part.meshName;
                for(char& c:label)c=char(std::tolower((unsigned char)c));
                return label.find("hair")!=std::string::npos||label=="inback";
            };
            std::set<RigPoint> envelope;
            // A separate rear lining shares its silhouette with the outer
            // locks. Preserve their common depth profile and reflection fit.
            bool layered=std::any_of(rig.parts.begin(),rig.parts.end(),
                [](const auto& part){return part.meshName=="InBack";});
            float depth[9]{},radius[2]{};
            for(auto& part:rig.parts){
                if(strands(part)||part.attachment!=ExternalPart::Attachment::None)continue;
                for(size_t j=0;j<part.skin.size();++j){
                    auto v=part.vertices[j];auto& w=part.skin[j];
                    auto& key=plan.targets[w.index[0]];
                    if(v[1]>=hip[1]-.4f*width&&v[1]<=shoulder[1]+.55f*width&&
                       std::abs(v[0])<=1.65f*width&&std::abs(v[2]-chest[2])<=1.7f*width){
                        float support=0;
                        for(int k=0;k<4;k++)if(w.weight[k]>0){
                            auto& bone=plan.targets[w.index[k]];
                            if(bone.starts_with("Spine")||bone.ends_with("Shoulder"))support+=w.weight[k];
                        }
                        if(support>.54f)envelope.insert(v);
                    }
                    if(w.weight[0]<.55f)continue;
                    if(layered&&key.starts_with("Spine")&&std::abs(v[0])<width&&
                       (part.meshName.starts_with("BodySkin")||part.meshName.starts_with("bodySkin")||part.meshName.starts_with("dress"))){
                        float z=chest[2]-v[2];
                        if(z>0&&z<=width*1.3f)for(int k=0;k<9;k++)
                            if(std::abs((v[1]-hip[1])/height-k*.125f)<.13f)depth[k]=std::max(depth[k],z);
                    }
                    if(key.ends_with("UpLeg")&&part.meshName.starts_with("bodySkin")){
                        auto h=to.at(key);
                        if(v[1]<h[1]&&v[1]>h[1]-.23f*height)
                            radius[v[0]>0]=std::max(radius[v[0]>0],std::hypot(v[0]-h[0],v[2]-h[2]));
                    }
                }
            }
            int wingJoint=-1;
            for(const auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::Wings&&!part.skin.empty()){
                wingJoint=part.skin.front().index[0];break;
            }
            const float rearReserve=RearHairFit::clearance(rig,shoulder,width);
            // Equal positions at material seams must get the same offset.
            std::map<RigPoint,std::pair<float,float>> response;
            for(auto& part:rig.parts){
                bool hair=strands(part);
                bool paired=layered&&(part.meshName=="InBack"||part.meshName=="backHair"||
                                      part.meshName=="backhair"||part.meshName=="BackHair");
                if(hair&&(pinned.count(&part)||envelope.empty()||
                          part.attachment!=ExternalPart::Attachment::None))continue;
                if(!hair&&(useNative||part.meshName!="skirt"))continue;
                for(size_t j=0;j<part.skin.size();j++){
                    auto& v=part.vertices[j];auto& w=part.skin[j];
                    if(hair){
                        if(paired){
                            float u=std::clamp(8*(v[1]-hip[1])/height,0.f,8.f);
                            int k=std::min(7,int(u));float z=std::lerp(depth[k],depth[k+1],u-k);
                            float rear=chest[2]-v[2];
                            float contact=smooth((z+.85f*width-rear)/(.75f*width))*
                                smooth((rear-.25f*width)/(.55f*width))*smooth((shoulder[1]+.065f-v[1])/.12f)*
                                smooth((1.7f*width-std::abs(v[0]))/(.75f*width));
                            if(z<.2f*width)continue;
                            v[2]-=contact*.18f*width;
                            blend(w,unique.at("Spine2"),.48f*contact);
                            continue;
                        }
                        float dz=v[2]-chest[2],hairSide=dz<0?-1.f:1.f;
                        float fade=smooth((std::abs(dz)/width-.15f)/.30f)*
                            smooth((shoulder[1]+.49f*width-v[1])/(.78f*width))*
                            smooth((v[1]-hip[1]+.27f*width)/(.8f*width))*
                            smooth((2.25f-std::abs(v[0])/width)/.53f);
                        if(!fade)continue;
                        auto [it,added]=response.try_emplace(v);
                        if(added){
                            // A tapered support surface avoids steps at slice boundaries.
                            float supportDepth=-width;
                            for(auto& q:envelope){
                                float z=hairSide*(q[2]-v[2]);
                                if(z<=supportDepth)continue;
                                float x=q[0]-v[0],y=q[1]-v[1];
                                supportDepth=std::max(supportDepth,z-.45f*std::sqrt(x*x+y*y));
                            }
                            float contact=smooth((supportDepth/width+.97f)/.98f);
                            // Front locks need clearance but must remain free when
                            // the head turns away from the chest.
                            float follow=hairSide<0?.28f:.10f;
                            // SCSP derives one reflection sphere from the source
                            // hairstyle. Stay within its uniform-fit tolerance.
                            float reserve=rig.profile=="SCSP"?.14f:.38f;
                            it->second={hairSide*fade*reserve*width*contact,fade*follow*smooth((supportDepth/width+1.f)*2.f)};
                        }
                        v[2]+=it->second.first;
                        blend(w,unique.at("Spine2"),it->second.second);
                    }else{
                        std::string key=v[0]<0?"LeftUpLeg":"RightUpLeg";
                        if(!unique.count(key))continue;
                        auto h=to.at(key);float r=radius[v[0]>0];
                        if(r<.03f||std::abs(h[0])<.01f)continue;
                        float y=(h[1]-v[1])/r;
                        float t=smooth((y+.30f)/.48f)*smooth((.95f-y)/.56f)*smooth(v[0]/h[0])*
                            smooth((1.85f-std::hypot(v[0]-h[0],v[2]-h[2])/r)/.9f);
                        if(legacySkart)ExternalSwing::supportPanel(w,unique.at(key),ExternalSwing::panelSupport*t);
                        else blend(w,unique.at(key),.54f*t);
                    }
                }
                if(hair&&unique.count("Head"))
                    RearHairFit::apply(part,unique.at("Spine2"),unique.at("Head"),shoulder[1],width,rearReserve,wingJoint);
                if(hair&&rig.profile!="PMX")
                    ExternalHairRoots::fit(part,unique,shoulder[1],to.at("Head"),width,rig.parts,strands);
            }
        }
    }
    // Independent SCSP panels solve clearance against posed legs.
    // Preserve the fitted spacing of ornaments sewn to their panels.
    // Fit tight hems to the converted thigh envelope in bind space.
    // Sample support planes on the actual leg surfaces, excluding Swing
    // panels. Keep the waist and the inside of capped underskirts intact.
    if((rig.profile!="SCSP"||!drapeSource.links.empty())&&!useNative&&to.count("LeftUpLeg")&&to.count("RightUpLeg")){
        auto hip=to.at("LeftUpLeg");
        float scale=std::clamp(std::abs(hip[0])/.072f,.7f,1.4f);
        struct Plane {float x,z,h=-1;};
        std::array<Plane,64> hull{};
        for(size_t j=0;j<hull.size();++j){
            float t=6.28318531f*float(j)/float(hull.size());
            hull[j]={std::cos(t),std::sin(t)};
        }
        std::vector<std::pair<RigPoint*,bool>> hem;
        for(auto& part:rig.parts)for(size_t j=0;j<part.skin.size();++j){
            auto& v=part.vertices[j];auto& w=part.skin[j];
            float drop=(hip[1]-v[1])/scale;
            if(drop<-.048f||drop>.19f)continue;
            float leg=0,cloth=0;
            for(int k=0;k<4;k++)if(w.weight[k]>0){
                auto& key=plan.targets[w.index[k]];
                if(key.find("Skirt")!=std::string::npos)cloth+=w.weight[k];
                if(key.ends_with("UpLeg"))leg+=w.weight[k];
            }
            if(cloth>0||part.meshName=="skirt")hem.emplace_back(&v,part.meshName=="skirt");
            else if(leg>.6f&&drop>=0&&drop<.11f)
                for(auto& plane:hull)plane.h=std::max(plane.h,plane.x*v[0]+plane.z*v[2]);
        }
        if(hull.front().h>std::abs(hip[0]))for(auto [p,separate]:hem){
            auto& v=*p;
            float x=v[0],z=v[2]-hip[2]+.017f*scale,r=std::hypot(x,z);
            if(r<.04f*scale)continue;
            x/=r;z/=r;
            float gap=1;
            for(auto plane:hull){
                float dot=x*plane.x+z*plane.z;
                if(dot>.45f)gap=std::min(gap,(plane.h-plane.x*v[0]-plane.z*v[2]+.012f*scale)/dot);
            }
            gap=std::max(0.f,gap);
            auto fade=[](float t){t=std::clamp(t,0.f,1.f);return t*t*(3-2*t);};
            float drop=(hip[1]-v[1])/scale;
            float push=.021f*scale*std::tanh(gap/(.024f*scale))*fade((.06f-gap/scale)/.032f)
                       *fade((drop+.048f)/.052f)*fade((.19f-drop)/.075f);
            // A dedicated tight panel can move inward past its static
            // envelope on a kick. Taper the reserve to zero at the waist,
            // around wide hems and below the upper thigh.
            if(separate)push+=.009f*scale*fade((drop+.027f)/.06f)*fade((.19f-drop)/.075f)
                               *fade((.19f-r/scale)/.05f)*fade((r/scale-.04f)/.04f);
            v[0]+=push*x;v[2]+=push*z;
        }
    }
    // Some CGSS costumes end each hidden thigh in an open ring well
    // above the hip. That ring rotates through the waistband on high
    // kicks. Only adjust a complete free rim with rigid leg ownership.
    if(!useNative&&rig.profile=="CGSS"&&std::any_of(plan.targets.begin(),plan.targets.end(),
       [](const auto& k){return k.find("Skirt")!=std::string::npos;})){
        for(auto& part:rig.parts)if(part.meshName=="M_Body"){
            std::map<std::pair<RigPoint,RigPoint>,int> edges;
            std::map<std::string,std::map<RigPoint,std::vector<RigPoint*>>> rims;
            for(size_t j=0;j<part.vertices.size();++j){
                auto& p=part.vertices[j];
                auto& q=part.vertices[j-j%3+(j+1)%3];
                ++edges[std::minmax(p,q)];
                auto& w=part.skin[j];auto& bone=plan.targets[w.index[0]];
                if(!bone.ends_with("UpLeg")||w.weight[0]<.999f)continue;
                auto& hip=to.at(bone);
                float height=p[1]-hip[1];
                if(height>.025f&&height<.085f)rims[bone][p].push_back(&p);
            }
            for(auto& [bone,rim]:rims){
                if(rim.size()<6)continue;
                std::map<RigPoint,int> degree;
                for(auto& [edge,count]:edges)if(count==1&&rim.count(edge.first)&&rim.count(edge.second)){
                    ++degree[edge.first];++degree[edge.second];
                }
                if(degree.size()!=rim.size()||std::any_of(degree.begin(),degree.end(),
                    [](const auto& e){return e.second!=2;}))continue;
                auto& hip=to.at(bone);
                for(auto& [point,copies]:rim)for(auto v:copies){
                    for(int c:{0,2})(*v)[c]=std::lerp(hip[c],point[c],.88f);
                    (*v)[1]=hip[1]+.018f;
                }
            }
        }
    }
    // The FBX pivot can sit above the glove. Estimate each proximal
    // section from the weighted surface before flexion, not the bone name.
    if(rig.profile=="CGSS"||rig.profile=="UMA"){
        std::map<int,std::pair<float,float>> bounds;
        for(auto& part:rig.parts)for(size_t j=0;j<part.skin.size();++j){
            auto& w=part.skin[j];auto& v=part.vertices[j];
            int id=w.index[0];auto& k=plan.targets[id];
            if(w.weight[0]<.55f||k.find("Hand")==std::string::npos||k.find("Thumb")!=std::string::npos||
               k.back()<'1'||k.back()>'3')continue;
            float dy=v[1]-to.at(k)[1];
            if(std::abs(dy)>.02f)continue;
            auto& b=bounds.try_emplace(id,dy,dy).first->second;
            b.first=std::min(b.first,dy);b.second=std::max(b.second,dy);
        }
        for(auto& part:rig.parts)for(size_t j=0;j<part.skin.size();++j){
            auto& w=part.skin[j];auto& v=part.vertices[j];
            for(int n=0;n<4;n++)if(w.weight[n]>0){
                auto it=bounds.find(w.index[n]);
                if(it==bounds.end())continue;
                auto [a,b]=it->second;
                if(b-a<.006f)continue;
                v[1]-=w.weight[n]*std::clamp(.5f*(a+b),-.009f,.009f);
                // The low-poly glove spans the palm crease in one triangle.
                // Preserve dorsal clearance as the proximal phalanx rotates.
                if(useRails)v[1]+=w.weight[n]*.003f;
            }
        }
    }
    // Blend across a knuckle in rest space. Restrict weights to one
    // digit and its own palm so adjacent fingers cannot pull each other.
    for(auto& part:rig.parts)for(size_t i=0;i<part.skin.size();i++){
        auto& w=part.skin[i];
        auto key=plan.targets.at(w.index[0]);
        if(key.size()<13||key.find("Hand")==std::string::npos||key.back()<'1'||key.back()>'3'||key.find("Thumb")!=std::string::npos)continue;
        auto base=key.substr(0,key.size()-1), palm=key.substr(0,key.find("Hand")+4);
        std::array<std::string,4> names{palm,base+"1",base+"2",base+"3"};
        if(!unique.count(palm)||!unique.count(names[1])||!unique.count(names[2])||!unique.count(names[3]))continue;
        std::array<float,4> original{};
        float sum=0;
        for(int j=0;j<4;j++)if(w.weight[j]>0){
            for(int n=0;n<4;n++)if(plan.targets[w.index[j]]==names[n]){
                original[n]+=w.weight[j];sum+=w.weight[j];break;
            }
        }
        if(sum<.99999f)continue;
        auto& v=part.vertices[i]; float sign=v[0]<0?-1.f:1.f;
        // These four source families are exported in a lateral T-pose.
        // Other rest directions retain their authored weights.
        float first=sign*to.at(names[1])[0],mid=sign*to.at(names[2])[0],last=sign*to.at(names[3])[0];
        if(mid-first<.012f||last-mid<.008f)continue;
        float lower=1;
        std::array<std::pair<float,int>,4> result{};
        for(int j=0;j<4;j++){
            float high=0;
            if(j<3){
                float x=sign*(v[0]-to.at(names[j+1])[0]);
                float r=j?std::min(.007f,(last-mid)*.55f):.010f;
                high=std::clamp(.5f+.5f*x/r,0.f,1.f);
            }
            result[j]={.35f*original[j]/sum+.65f*(lower-high),unique.at(names[j])};
            lower=high;
        }
        std::sort(result.rbegin(),result.rend());
        for(int j=0;j<4;j++){w.index[j]=result[j].second;w.weight[j]=result[j].first;}
    }
    // Distribute the bend across the two triangle rows adjoining a
    // palm crease. Do not transfer influence across separate digits.
    if(rig.profile=="CGSS"||rig.profile=="UMA"){
        std::map<RigPoint,std::map<int,float>> neighbors;
        auto finger=[&](int id){
            auto& key=plan.targets.at(id);
            if(key.find("Hand")==std::string::npos||key.find("Thumb")!=std::string::npos)return std::string{};
            if(key.ends_with("Hand"))return key;
            return key.back()>='1'&&key.back()<='3'?key.substr(0,key.size()-1):std::string{};
        };
        for(auto& part:rig.parts)for(size_t i=0;i<part.skin.size();++i){
            auto& w=part.skin[i];auto& v=part.vertices[i];
            auto base=finger(w.index[0]);if(base.empty())continue;
            for(int j=0;j<3;j++){
                auto l=i-i%3+j;
                if(l==i||Distance2(v,part.vertices[l])>.025f*.025f)continue;
                auto& u=part.skin[l];auto other=finger(u.index[0]);
                if(other.empty()||(!base.starts_with(other)&&!other.starts_with(base)))continue;
                for(int n=0;n<4;n++)if(u.weight[n]>0)neighbors[v][u.index[n]]+=u.weight[n];
            }
        }
        for(auto& part:rig.parts)for(size_t i=0;i<part.skin.size();++i){
            auto it=neighbors.find(part.vertices[i]);if(it==neighbors.end())continue;
            auto& w=part.skin[i];if(finger(w.index[0]).empty())continue;
            auto weights=it->second;
            float total=0;for(auto [key,value]:weights)total+=value;
            // CGSS has very few rows between the end joint and tip.
            // Keep the tip on the distal phalanx instead of averaging it
            // back onto the previous segment through a long triangle.
            float retention=2;
            auto& joint=plan.targets[w.index[0]];
            if(rig.profile=="CGSS"&&joint.ends_with("3")&&to.count(joint)){
                float beyond=std::abs(part.vertices[i][0])-std::abs(to.at(joint)[0]);
                retention+=15*std::clamp(beyond/.012f,0.f,1.f);
            }
            for(int n=0;n<4;n++)if(w.weight[n]>0)weights[w.index[n]]+=w.weight[n]*total*retention;
            std::vector<std::pair<float,int>> result;
            for(auto [id,x]:weights)result.emplace_back(x,id);
            std::sort(result.rbegin(),result.rend());result.resize(4);
            total=0;for(auto [x,id]:result)total+=x;
            for(int n=0;n<4;n++){w.index[n]=result[n].second;w.weight[n]=result[n].first/total;}
        }
    }
    // Anchor the interdigital web to the palm. Preserve distal articulation
    // and taper across the base of the finger instead of a hard weight cut.
    const float span=.024f;
    const float bias=useRails?0.f:((rig.profile=="MLTD"||rig.profile=="CGSS")?.012f:.004f);
    const float strength=rig.profile=="MLTD"?.4f:.75f;
    for(auto& part:rig.parts)for(size_t i=0;i<part.skin.size();i++){
        auto& w=part.skin[i]; auto& v=part.vertices[i];
        const std::string palm=v[0]<0?"LeftHand":"RightHand";
        if(!unique.count(palm))continue;
        float mass=0,root=0; bool other=false;
        for(int j=0;j<4;j++)if(w.weight[j]>0){
            const auto& k=plan.targets[w.index[j]];
            if(k==palm)continue;
            if(!k.starts_with(palm)||k.find("Thumb")!=std::string::npos||k.back()<'1'||k.back()>'3'){other=true;break;}
            auto base=k.substr(0,k.size()-1)+"1";
            if(!to.count(base)){other=true;break;}
            root+=w.weight[j]*std::abs(to.at(base)[0]);
            mass+=w.weight[j];
        }
        if(other||mass<.01f)continue;
        if(rig.profile=="SCSP"&&mass>.999f&&w.weight[1]<.001f)continue;
        float x=std::abs(v[0])-root/mass;
        if(x<-.035f||x>.035f)continue;
        float t=std::clamp(.5f+.5f*(x-bias)/span,0.f,1.f);
        float palmShare=1-t*t*(3-2*t);
        float share=std::lerp(1-mass,palmShare,strength);
        std::array<std::pair<float,int>,5> weights{};
        weights[4]={share,unique.at(palm)};
        for(int j=0;j<4;j++)if(w.weight[j]>0&&plan.targets[w.index[j]]!=palm)
            weights[j]={w.weight[j]*(1-share)/mass,w.index[j]};
        std::sort(weights.rbegin(),weights.rend());
        for(int j=0;j<4;j++){
            w.index[j]=weights[j].second;
            w.weight[j]=weights[j].first/(1-weights[4].first);
        }
    }
    // CGSS splits the shoulder ring at the atlas cut. Both sides can
    // already be open in the FBX. Pair boundary edges only when both
    // endpoints agree and the neighbouring edges confirm the match.
    std::vector<std::vector<Cut>> seams;
    if(rig.profile=="CGSS")for(auto& part:rig.parts){
        if(part.meshName!="M_Body")continue;
        using Key=std::array<int,3>;
        using Edge=std::pair<Key,Key>;
        std::map<Key,std::vector<Cut>> points;
        std::map<Edge,int> counts;
        for(size_t j=0;j<part.vertices.size();j+=3){
            Key keys[3];bool near=false;
            for(int k=0;k<3;k++){
                auto& v=part.vertices.at(j+k);
                auto& shoulder=to.at(v[0]<0?"LeftArm":"RightArm");
                near|=Distance2(v,shoulder)<.115f*.115f;
                for(int c=0;c<3;c++)keys[k][c]=int(std::round(v[c]*10000));
            }
            if(!near)continue;
            for(int k=0;k<3;k++){
                points[keys[k]].push_back({&part.skin[j+k],&part.vertices[j+k],&part.normals[j+k]});
                ++counts[std::minmax(keys[k],keys[(k+1)%3])];
            }
        }
        std::vector<Edge> open;
        for(auto& [e,count]:counts)if(count==1)open.push_back(e);
        auto dist=[&](Key a,Key b){return Distance2(*points.at(a)[0].position,*points.at(b)[0].position);};
        std::map<Edge,int> votes;
        for(size_t i=0;i<open.size();i++){
            auto [a,b]=open[i];
            for(size_t j=i+1;j<open.size();j++){
                auto [c,d]=open[j];
                if(dist(a,c)+dist(b,d)>dist(a,d)+dist(b,c))std::swap(c,d);
                float limit=std::min(.007f*.007f,.20f*std::min(dist(a,b),dist(c,d)));
                if(dist(a,c)>=limit||dist(b,d)>=limit)continue;
                if(a!=c)++votes[std::minmax(a,c)];
                if(b!=d)++votes[std::minmax(b,d)];
            }
        }
        // Unique partners only. Include every expanded triangle corner,
        // even if the inner ring is predominantly driven by the chest.
        std::map<Key,int> partners;
        for(auto& [e,count]:votes)if(count>=2){++partners[e.first];++partners[e.second];}
        for(auto& [e,count]:votes)if(count>=2&&partners[e.first]==1&&partners[e.second]==1){
            auto& seam=seams.emplace_back();
            for(auto key:{e.first,e.second})seam.insert(seam.end(),points[key].begin(),points[key].end());
        }
    }
    auto reconcile=[&](const std::vector<Cut>& group,bool weightsOnly=false){
        if(group.size()<2)return;
        std::map<int,float> total;
        RigPoint center{},normal{};
        for(auto [w,v,n]:group){
            for(int i=0;i<4;i++)if(w->weight[i]>0)total[w->index[i]]+=w->weight[i];
            for(int i=0;i<3;i++){center[i]+=(*v)[i]/float(group.size());normal[i]+=(*n)[i];}
        }
        if(!weightsOnly&&rig.profile=="CGSS"){
            float length=std::hypot(normal[0],normal[1],normal[2]);
            bool smooth=length>.001f;
            if(smooth)for(float& c:normal)c/=length;
            for(auto [w,v,n]:group){
                *v=center;
                float dot=0;for(int i=0;i<3;i++)dot+=normal[i]*(*n)[i];
                smooth&=dot>.94f;
            }
            // Closing a shoulder atlas cut must not weld the artist's
            // split normals. Keep the existing distal limb smoothing.
            auto side=center[0]<0?"Left":"Right";
            const auto& arm=to.at(std::string(side)+"Arm");
            const auto& elbow=to.at(std::string(side)+"ForeArm");
            if(smooth&&std::abs(center[0])>.5f*(std::abs(arm[0])+std::abs(elbow[0])))
                for(auto& cut:group)*cut.normal=normal;
        }
        std::vector<std::pair<float,int>> sorted;
        for(auto [id,weight]:total)sorted.emplace_back(weight,id);
        std::sort(sorted.rbegin(),sorted.rend());
        sorted.resize(4);
        float sum=0;for(auto [value,id]:sorted)sum+=value;
        for(auto [w,v,n]:group)for(int i=0;i<4;i++){
            w->weight[i]=sorted[i].first/sum;w->index[i]=sorted[i].second;
        }
    };
    auto outsideArm=[&](const Cut& cut){
        auto& key=plan.targets.at(cut.skin->index[0]);
        return key.find("Arm")==key.npos&&key.find("Hand")==key.npos&&key.find("Shoulder")==key.npos;
    };
    // Shoulder fitting can move a shared corner from spine-dominant to
    // shoulder-dominant. Keep candidates until the final weights are known.
    std::vector<Cut> initial;
    for(auto& [point,group]:cuts){
        if(group.size()<2)continue;
        initial=group;
        std::erase_if(initial,outsideArm);
        reconcile(initial);
    }
    for(auto& seam:seams)reconcile(seam);
    FitShoulderBand(rig,unique,to);
    FitThumbCreases(rig,unique,to);
    // Match the measured native distal glove sections relative to DIP.
    // Fit only the free end, leaving the shared crease and palm intact.
    if(rig.profile=="CGSS"&&useRails){
        struct Tip {const char* digit;float length,y,z,segment;};
        constexpr Tip tips[]={{"Index",16.9f,-2.1f,.35f,14.6f},{"Middle",18.4f,-2.5f,.05f,17.1f},
                              {"Ring",17.4f,-1.9f,.25f,17.f},{"Pinky",15.3f,-1.5f,-.25f,11.6f}};
        for(std::string side:{"LeftHand","RightHand"})for(auto tip:tips){
            auto key=side+tip.digit;
            if(!unique.count(key+"3"))continue;
            int id=unique.at(key+"3");auto pivot=to.at(key+"3");
            float sign=pivot[0]<0?-1.f:1.f;
            float scale=std::clamp(std::abs(pivot[0]-to.at(key+"2")[0])/(tip.segment*.001f),.8f,1.2f);
            std::vector<RigPoint*> points;
            RigPoint lo{0,1,1},hi{0,-1,-1};
            for(auto& part:rig.parts)for(size_t j=0;j<part.skin.size();j++){
                auto& w=part.skin[j];auto& v=part.vertices[j];
                if(w.index[0]!=id||w.weight[0]<.45f)continue;
                float x=sign*(v[0]-pivot[0]);
                if(x<=0||x>.032f)continue;
                points.push_back(&v);
                hi[0]=std::max(hi[0],x);
                for(int c:{1,2}){lo[c]=std::min(lo[c],v[c]);hi[c]=std::max(hi[c],v[c]);}
            }
            if(hi[0]<.01f)continue;
            float ratio=std::clamp(tip.length*.001f*scale/hi[0],.79f,1.f);
            for(auto v:points){
                float x=sign*((*v)[0]-pivot[0]),t=std::min(1.f,x/(hi[0]*.8f));
                (*v)[0]=pivot[0]+sign*x*ratio;
                for(int c:{1,2}){
                    float shift=pivot[c]+(c==1?tip.y:sign*tip.z)*.001f*scale-(lo[c]+hi[c])*.5f;
                    (*v)[c]+=std::clamp(shift,-.004f,.004f)*t*t*(3-2*t);
                }
            }
        }
    }
    // Beyond the web, flexing one digit must not drag its neighbour.
    // Retain the joint number when transferring a stray influence.
    for(auto& part:rig.parts)for(size_t i=0;i<part.skin.size();++i){
        auto& w=part.skin[i];
        const auto& key=plan.targets.at(w.index[0]);
        auto hand=key.find("Hand");
        if(hand==std::string::npos||key.back()<'1'||key.back()>'3'||key.find("Thumb")!=std::string::npos)continue;
        auto base=key.substr(0,key.size()-1),palm=key.substr(0,hand+4);
        if(!to.count(base+"1")||!to.count(base+"2"))continue;
        float root=std::abs(to.at(base+"1")[0]);
        float length=std::abs(to.at(base+"2")[0])-root;
        if(length<.012f)continue;
        float t=std::clamp((std::abs(part.vertices[i][0])-root)/(.45f*length),0.f,1.f);
        if(t<=0)continue;
        t=t*t*(3-2*t);
        std::map<int,float> sums;
        bool changed=false;
        for(int j=0;j<4;j++)if(w.weight[j]>0){
            int id=w.index[j];float mass=w.weight[j];
            const auto& k=plan.targets.at(id);
            if(k.starts_with(palm)&&!k.starts_with(base)&&k.find("Thumb")==std::string::npos&&
               k.back()>='1'&&k.back()<='3'&&unique.count(base+k.back())){
                sums[unique.at(base+k.back())]+=mass*t;
                mass*=1-t;changed=true;
            }
            if(mass>0)sums[id]+=mass;
        }
        if(!changed)continue;
        std::vector<std::pair<float,int>> sorted;
        for(auto [id,mass]:sums)sorted.emplace_back(mass,id);
        std::sort(sorted.rbegin(),sorted.rend());
        sorted.resize(4);
        float total=0;
        for(auto [mass,id]:sorted)total+=mass;
        for(int j=0;j<4;j++){w.index[j]=sorted[j].second;w.weight[j]=sorted[j].first/total;}
    }
    // A fitted knuckle can fold a narrow glove triangle even with correct
    // weights. Enforce a small positive signed area in the original normal
    // direction. Move coincident UV corners together, including across parts.
    if(!handRest.empty()){
        struct Face {RigPoint *a,*b,*c,normal;float minimum;};
        std::vector<Face> constraints;
        std::map<RigPoint,std::vector<RigPoint*>> copies;
        auto sub=[](RigPoint a,RigPoint b){for(int k=0;k<3;k++)a[k]-=b[k];return a;};
        auto cross=[](RigPoint a,RigPoint b)->RigPoint{
            return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
        };
        auto dot=[](RigPoint a,RigPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
        for(size_t pi=0;pi<rig.parts.size();++pi){
            auto& p=rig.parts[pi];auto& rest=handRest[pi];
            if(rest.empty())continue;
            for(size_t j=0;j<p.triangles.size();j+=3){
                int a=p.triangles[j],b=p.triangles[j+1],c=p.triangles[j+2];
                bool hand=false;
                for(int k:{a,b,c})hand|=plan.targets[p.skin[k].index[0]].find("Hand")!=std::string::npos;
                if(!hand)continue;
                RigPoint n{};
                for(int k:{a,b,c}){
                    copies[rest[k]].push_back(&p.vertices[k]);
                    for(int l=0;l<3;l++)n[l]+=p.normals[k][l];
                }
                float area=dot(n,cross(sub(rest[b],rest[a]),sub(rest[c],rest[a])));
                if(area<0){
                    std::swap(p.triangles[j+1],p.triangles[j+2]);
                    std::swap(b,c);area=-area;
                }
                constraints.push_back({&p.vertices[a],&p.vertices[b],&p.vertices[c],n,area*.04f});
            }
        }
        std::map<RigPoint*,std::vector<RigPoint*>*> groups;
        for(auto& [key,vs]:copies)for(auto v:vs)groups[v]=&vs;
        for(int pass=0;pass<12;++pass){
            bool changed=false;
            for(auto& [a,b,c,n,minimum]:constraints){
                float gap=minimum-dot(n,cross(sub(*b,*a),sub(*c,*a)));
                if(gap<=1.e-10f)continue;
                auto da=cross(sub(*b,*c),n),db=cross(sub(*c,*a),n),dc=cross(sub(*a,*b),n);
                float factor=gap/std::max(1.e-12f,dot(da,da)+dot(db,db)+dot(dc,dc));
                auto shift=[&](RigPoint* pos,RigPoint direction){
                    for(auto v:*groups.at(pos))for(int k=0;k<3;k++)
                        (*v)[k]+=std::clamp(direction[k]*factor,-.001f,.001f);
                };
                shift(a,da);shift(b,db);shift(c,dc);changed=true;
            }
            if(!changed)break;
        }
    }
    // Matching ankle pivots leaves the original heel height below the
    // carrier floor. Keep the shoe rigid and fade the displacement into
    // the lower leg. Never use a skirt hem or a detached prop as a sole.
    if(rig.profile=="MLTD"||rig.profile=="SCSP"||rig.profile=="CGSS"||rig.profile=="UMA"||rig.profile=="SEKAI"){
        struct Contact {float ankle,shin,sole=1;int samples=0;};
        Contact feet[2]{};
        std::vector<int> region(plan.targets.size(),-1);
        for(int i=0;i<2;i++){
            std::string side=i?"Right":"Left";
            auto& f=feet[i];
            f.ankle=to.at(side+"Foot")[1];
            f.shin=to.at(side+"Leg")[1]-f.ankle;
            for(size_t j=0;j<plan.targets.size();++j){
                auto& k=plan.targets[j];
                if(k==side+"Foot"||k==side+"ToeBase")region[j]=i;
                else if(k.starts_with(side+"Leg")||k.starts_with(side+"Knee"))region[j]=i+2;
            }
        }
        for(auto& p:rig.parts)if(p.attachment==ExternalPart::Attachment::None)
            for(size_t j=0;j<p.skin.size();++j){
                auto& w=p.skin[j];
                float mass[2]{};
                for(int k=0;k<4;k++)if(w.weight[k]>0){
                    int r=region.at(w.index[k]);
                    if(r==0||r==1)mass[r]+=w.weight[k];
                }
                for(int r=0;r<2;r++)if(mass[r]>.70f){
                    feet[r].sole=std::min(feet[r].sole,p.vertices[j][1]);
                    feet[r].samples++;
                }
            }
        auto valid=[](const Contact& f){
            return f.samples>=12&&f.ankle>.04f&&f.ankle<.18f&&f.shin>.2f&&
                   std::abs(f.sole)<.60f*f.ankle;
        };
        if(valid(feet[0])&&valid(feet[1])&&std::abs(feet[0].sole-feet[1].sole)<.005f){
            float shift=-.5f*(feet[0].sole+feet[1].sole);
            if(std::abs(shift)>.002f)for(auto& p:rig.parts)if(p.attachment==ExternalPart::Attachment::None)
                for(size_t j=0;j<p.skin.size();++j){
                    auto& v=p.vertices[j];
                    auto& f=feet[v[0]>0];
                    if(v[1]>=f.ankle+.45f*f.shin)continue;
                    auto& w=p.skin[j];
                    float mass=0;
                    for(int k=0;k<4;k++)if(w.weight[k]>0&&region.at(w.index[k])>=0)mass+=w.weight[k];
                    float t=std::clamp((v[1]-f.ankle)/(.45f*f.shin),0.f,1.f);
                    v[1]+=shift*(1-t*t*(3-2*t))*std::min(1.f,mass/.70f);
                }
        }
    }
    // The finger-web test measures edges across materials. Seed it
    // from the aligned seam, not from two different joint offsets.
    FingerFit::matchScspHandSeams(rig,handSeams,true);
    FingerFit::fit(rig,unique,to);
    // Shoulder and finger-web fitting can separate shared UV corners.
    // Merge only divergent arm weights, preserving bind geometry and normals.
    for(auto& [point,group]:cuts){
        if(group.size()<2)continue;
        std::erase_if(group,outsideArm);
        if(group.size()<2)continue;
        const auto& first=*group.front().skin;
        if(std::any_of(group.begin()+1,group.end(),[&](const Cut& c){
            for(int k=0;k<4;k++)if(first.index[k]!=c.skin->index[k]||
                first.weight[k]!=c.skin->weight[k])return true;
            return false;
        }))reconcile(group,true);
    }
    if(useNative){
        auto cuffs=native->apply(rig,target,plan,unique,panels);
        if(to.count("LeftUpLeg")&&to.count("RightUpLeg")){
            NativeSkirtSkin::clearThighs(rig,panels,to.at("LeftUpLeg"),to.at("RightUpLeg"),cuffs,!drapeSource.links.empty());
            NativeSkirtSkin::matchLining(rig,panels,plan,std::abs(to.at("LeftUpLeg")[0]-to.at("RightUpLeg")[0])*.5f);
            if(cuffs.anchors.empty())NativeSkirtSkin::keepSeams(rig,panels,sourcePanels);
        }
    }
    for(auto& part:rig.parts)for(auto& w:part.skin)for(int j=0;j<4;j++)if(w.weight[j]>0){
        auto& key=plan.targets[w.index[j]];
        if(key.ends_with("_S"))++plan.weightedTargets[key];
    }
    for(auto& [source,votes]:skirtTargets){
        auto it=plan.secondary.find(source);
        if(it==plan.secondary.end()||plan.weightedTargets.count(it->second))continue;
        float best=0;
        for(auto [id,mass]:votes)if(mass>best&&plan.weightedTargets.count(plan.targets[id])){
            it->second=plan.targets[id];best=mass;
        }
    }
    FingerFit::fitScspPads(rig,plan);
    FingerFit::matchScspHandSeams(rig,handSeams);
    SekaiCuff::fit(rig,plan,to);
    plan.drapes=drapeSource.fitted(rig);
    for(auto [i,j]:panels)plan.panels.insert(rig.parts.at(i).vertices.at(j));
    return plan;
}
}

