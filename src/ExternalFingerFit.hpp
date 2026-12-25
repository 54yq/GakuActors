#pragma once
#include "ExternalFbx.hpp"
#include "ExternalFingerWeb.hpp"
#include "ExternalFingerSurface.hpp"
#include "GripChannels.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors {
// Fit non-thumb finger creases in a lateral bind pose.
// Use local bend tests at import time. Runtime animation remains native.
namespace FingerFit {
// Beyond the DIP joint the palm cannot support the fingertip. A small
// residual palm weight creates a long lever when the finger curls.
inline void releasePad(RigWeight& w,int palm,int middle,int tip,float distance){
    if(w.index[0]!=tip||distance<=0||distance>.03f)return;
    bool attached=false;
    for(int k=1;k<4;++k)if(w.weight[k]>0){
        if(w.index[k]==palm)attached=true;
        else if(w.index[k]!=middle)return;
    }
    if(!attached)return;
    float t=std::min(1.f,distance/.003f);
    t*=t*(3.f-2.f*t);
    for(int k=1;k<4;++k)if(w.index[k]==palm&&w.weight[k]>0){
        float shift=w.weight[k]*t;
        w.weight[0]+=shift;
        w.weight[k]-=shift;
        if(!w.weight[k])w.index[k]=0;
    }
    for(int k=2;k<4;++k)for(int j=k;j>1&&w.weight[j]>w.weight[j-1];--j){
        std::swap(w.index[j],w.index[j-1]);
        std::swap(w.weight[j],w.weight[j-1]);
    }
}

struct Point {
    float x{},y{};
    Point operator+(Point b)const{return {x+b.x,y+b.y};}
    Point operator-(Point b)const{return {x-b.x,y-b.y};}
    Point operator*(float s)const{return {x*s,y*s};}
    float dot(Point b)const{return x*b.x+y*b.y;}
};
struct Pose {
    Point start,change;
    Point at(float w)const{return start+change*w;}
};
struct Node {
    RigPoint p;
    std::vector<RigWeight*> copies;
    float mass{},initial{},weight{},gradient{},curvature{};
    int lower{};
    std::array<Pose,4> poses;
};
inline void refine(ExternalRig& rig,const std::map<std::string,int>& ids,
                   const std::map<std::string,RigPoint>& pivots){
    for(std::string hand:{"LeftHand","RightHand"}){
        std::string digit[]={"Index","Middle","Ring","Pinky"};
        if(!ids.count(hand))continue;
        int palm=ids.at(hand),root[4]{},hinge[4]{},distal[4]{};
        std::map<int,int> finger;
        RigPoint start[4]{},middle[4]{},end[4]{};
        bool valid=true;
        for(int d=0;d<4;++d)for(int j=1;j<=3;++j){
            auto key=hand+digit[d]+std::to_string(j);
            if(!ids.count(key)||!pivots.count(key)){valid=false;continue;}
            int id=ids.at(key);
            finger[id]=d;
            if(j==1){root[d]=id;start[d]=pivots.at(key);}
            if(j==2){middle[d]=pivots.at(key);hinge[d]=id;}
            if(j==3){end[d]=pivots.at(key);distal[d]=id;}
        }
        if(!valid||finger.size()!=12||finger.count(palm))continue;
        float sign=start[0][0]<0?-1.f:1.f;
        float span[4];
        for(int d=0;d<4;++d){
            span[d]=sign*(end[d][0]-start[d][0]);
            if(span[d]<.025f||span[d]>.075f||std::abs(end[d][1]-start[d][1])>.003f||
               std::abs(end[d][2]-start[d][2])>.003f)valid=false;
        }
        if(!valid)continue;
        auto which=[&](const RigWeight& w){
            auto it=finger.find(w.index[0]);
            if(it==finger.end())return -1;
            for(int k=1;k<4;++k)if(w.weight[k]>0&&w.index[k]!=palm&&!finger.count(w.index[k]))return -1;
            return it->second;
        };
        float low[4]{},high[4]{},length[4]{};
        int count[4]{},shared[4]{};
        // Only an actual web edge can seed a blend. Proximity alone would
        // weld independent fingers, especially in closed glove meshes.
        std::map<std::pair<RigPoint,int>,std::pair<float,int>> bridges;
        for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None){
            if(std::none_of(part.skin.begin(),part.skin.end(),[&](auto& w){return which(w)>=0;}))continue;
            for(size_t i=0;i<part.skin.size();++i){
                int d=which(part.skin[i]);if(d<0)continue;
                auto p=part.vertices.at(i);
                float x=sign*(p[0]-end[d][0]);
                if(x<-.003f||x>.03f)continue;
                float y=p[1]-end[d][1];
                if(x>.004f&&part.skin[i].weight[0]<.85f)++shared[d];
                length[d]=std::max(length[d],x);
                low[d]=std::min(low[d],y);high[d]=std::max(high[d],y);++count[d];
            }
            for(size_t j=2;j<part.triangles.size();j+=3)for(int k=0;k<3;++k){
                auto i=part.triangles[j-2+k],l=part.triangles[j-2+(k+1)%3];
                int d=which(part.skin.at(i)),e=which(part.skin.at(l));
                if(d<0||e<0||std::abs(d-e)!=1||part.skin[i].index[0]!=root[d]||part.skin[l].index[0]!=root[e])continue;
                auto p=part.vertices[i],q=part.vertices[l];
                float len=0;
                for(int c=0;c<3;++c)len+=(p[c]-q[c])*(p[c]-q[c]);
                float mix=.42f*std::clamp((.010f-std::sqrt(len))/.009f,0.f,1.f);
                // Near-coincident web corners need nearly equal influences.
                mix+=.07f*std::clamp((.0015f-std::sqrt(len))/.001f,0.f,1.f);
                if(mix<=0)continue;
                for(auto [key,id]:{std::pair{std::make_pair(p,d),root[e]},std::pair{std::make_pair(q,e),root[d]}}){
                    auto& entry=bridges[key];
                    if(mix>entry.first)entry={mix,id};
                }
            }
        }
        // Reference pad depths below each distal axis, in metres. Measured
        // against the grip surface, with less reach towards the little finger.
        constexpr float reach[]={.0078f,.0082f,.0065f,.0047f};
        float thickness=0;
        for(int d=0;d<3;++d)thickness+=std::min(.018f,high[d]-low[d]);
        float broad=std::clamp((thickness/3.f-.0125f)/.0015f,0.f,1.f);
        for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None){
            RigMorph grip{GripChannels::names[hand=="RightHand"],{}};
            RigMorph tips[5];
            for(int j=0;j<5;++j)tips[j].name=GripChannels::names[2+2*j+(hand=="RightHand")];
            for(size_t i=0;i<part.skin.size();++i){
                auto& w=part.skin[i];int d=which(w);
                if(d<0||count[d]<12||high[d]-low[d]<.006f||high[d]-low[d]>.018f)continue;
                auto& p=part.vertices.at(i);

                if(sign*(p[0]-end[d][0])>.03f)continue;
                releasePad(w,palm,hinge[d],distal[d],sign*(p[0]-end[d][0]));
                if(w.index[0]==root[d]){
                    float x=sign*(p[0]-start[d][0]);
                    float excess=std::clamp(x/.009f,0.f,1.f)*std::clamp((low[d]+.011f)/.005f,0.f,1.f);
                    for(int k=1;k<4;++k)if(w.index[k]==palm&&w.weight[k]>.045f){
                        float delta=(w.weight[k]-.045f)*excess;
                        w.weight[0]+=delta;w.weight[k]-=delta;
                    }
                    float mix=0;int id=-1;
                    float proximal=sign*(middle[d][0]-start[d][0]);
                    if(proximal<=0)continue;
                    float fade=std::clamp((.5f-x/proximal)/.2f,0.f,1.f);
                    fade=fade*fade*(3.f-2.f*fade);
                    for(auto& [key,val]:bridges)if(key.second==d){
                        float len=0;
                        for(int c=0;c<3;++c)len+=(p[c]-key.first[c])*(p[c]-key.first[c]);
                        float radius=high[d]-low[d]<.009f?.012f:.009f;
                        float s=val.first*std::max(0.f,1.f-std::sqrt(len)/radius);
                        // Keep the proximal cutoff for long triangles. A short
                        // cross-digit edge is a physical web even beyond it.
                        float sharedEdge=std::clamp((val.first-.255f)/.052f,0.f,1.f);
                        float local=std::clamp((.78f-x/proximal)/.16f,0.f,1.f);
                        s*=std::max(fade,sharedEdge*local);
                        if(s>mix){mix=s;id=val.second;}
                    }
                    if(mix>0){
                        int slot=-1;
                        for(int k=1;k<4;++k){
                            if(w.index[k]==id){slot=k;break;}
                            if(slot<0&&!w.weight[k])slot=k;
                        }
                        if(slot>0){
                            float delta=std::max(0.f,mix*(w.weight[0]+w.weight[slot])-w.weight[slot]);
                            w.weight[0]-=delta;w.weight[slot]+=delta;w.index[slot]=id;
                        }
                    }
                }
                // Leave the open hand in its fitted bind pose. Unity blends
                // this correction before skinning, independently on each hand.
                // Spread the offset over the digit. Delay part of the change
                // on thin pads to avoid compressing the distal crease.
                float t=std::clamp((sign*(p[0]-start[d][0])/span[d]-.20f)/.80f,0.f,1.f);
                float target=reach[d];
                // Longer little fingers wrap farther around the tapered handle.
                if(d==3)target+=std::clamp((.018f-length[d])*.4f,-.0003f,.001f);
                float shift=std::clamp(target+low[d],-.003f,.003f);
                float thin=std::clamp((.0105f-(high[d]-low[d]))/.003f,0.f,.46f);
                float tip=std::clamp(sign*(p[0]-end[d][0])/std::max(.012f,length[d]),0.f,1.f);
                float dy=-shift*t*t*(3-2*t)+std::max(0.f,shift)*thin*(t*t*(3-2*t)-1.25f*tip);
                float x=sign*(p[0]-start[d][0]);
                float rise=std::clamp(x/.010f,0.f,1.f);
                float overhang=-low[d]-.0067f;
                if(overhang>0)dy+=std::min(.0018f,overhang)*rise*(1-t);
                // Retain anatomical centering when released. A high dorsal
                // envelope or an overhanging pad strains the open crease too.
                float blended=std::clamp(6.f*shared[d]/count[d],0.f,1.f);
                float dorsal=blended*std::clamp((high[d]-.0045f)/.001f,0.f,1.f);
                float thick=std::clamp((overhang-.0023f)/.0004f,0.f,1.f);
                float inner=std::clamp((start[d][1]-p[1]-.004f)/.004f,0.f,1.f);
                thick=std::max(thick,inner*std::clamp((overhang-.0011f)/.0005f,0.f,1.f));
                // A palm-side correction must not push an already high
                // knuckle farther out on release. Leave this part in the
                // grip channel so full closure still reaches the same pad.
                float relaxed=dorsal;
                if(dy>0)relaxed*=std::clamp((start[d][1]+.0055f-p[1])/.001f,0.f,1.f);
                float rest=dy*std::max(relaxed,.65f*thick*std::clamp((x-.011f)/.010f,0.f,1.f));
                p[1]+=rest;dy-=rest;
                auto channel=[&](int j,float extra){
                    if(extra<=1.e-7f)return;
                    if(tips[j].delta.empty())tips[j].delta.resize(part.vertices.size());
                    tips[j].delta[i][1]=-extra;
                };
                // The web and the fingertip can touch opposite sides of
                // the handle. They need independent limits.
                if(d==3&&w.index[0]==root[d]){
                    float a=std::clamp(1.f-std::abs(x-.014f)/.024f,0.f,1.f);
                    float reserve=.0026f*a*a*(3-2*a)*std::clamp(x/.004f,0.f,1.f);
                    dy+=reserve;channel(4,reserve);
                }
                {
                    float shortfall=std::clamp((.023f-length[d])/.005f,0.f,1.f);
                    float curl=std::clamp((sign*(p[0]-end[d][0])+.006f)/.015f,0.f,1.f);
                    // At full travel the two channels cancel the reserve.
                    // Near the collar even a thick index may need to back off.
                    float reserve=d==0?.004f*curl*curl*(3-2*curl):0.f;
                    dy+=reserve;
                    float extra=reserve+(shift>0?.0055f*shortfall*(thin/.46f)*curl*curl*(3-2*curl):0.f);
                    // Blended distal corners rotate less than the last
                    // phalanx. Supply bounded additional travel for them.
                    float spread=dorsal*broad;
                    float ramp=std::clamp((sign*(p[0]-end[d][0])+.007f)/.016f,0.f,1.f);
                    float reachLimit=std::min(.008f,length[d]*.44f);
                    extra=std::max(extra,reserve+spread*reachLimit*ramp*ramp*(3-2*ramp));
                    if(d<2||spread>0)channel(d,extra);
                }
                if(std::abs(dy)<1.e-7f)continue;
                if(grip.delta.empty())grip.delta.resize(part.vertices.size());
                grip.delta[i][1]=dy;
            }
            if(!grip.delta.empty())part.morphs.push_back(std::move(grip));
            for(auto& m:tips)if(!m.delta.empty())part.morphs.push_back(std::move(m));
        }
        if(!bridges.empty())balanceWeb(rig,finger,root,start,sign,middle);
        conditionCreases(rig,finger,root,hinge,palm,start,sign);
        Surface::fit(rig,finger,palm,root,hinge,distal,start,middle,end,sign);
    }
}

inline void fit(ExternalRig& rig,const std::map<std::string,int>& ids,
                const std::map<std::string,RigPoint>& pivots){
    for(std::string hand:{"LeftHand","RightHand"})for(std::string digit:{"Index","Middle","Ring","Pinky"}){
        int bone[4];RigPoint pivot[4];
        bool valid=true;
        for(int k=0;k<4;++k){
            auto name=k?hand+digit+std::to_string(k):hand;
            if(!ids.count(name)||!pivots.count(name)){valid=false;break;}
            bone[k]=ids.at(name);pivot[k]=pivots.at(name);
        }
        if(!valid)continue;
        if(std::set<int>(bone,bone+4).size()!=4)continue;
        float sign=pivot[1][0]<0?-1.f:1.f;
        float first=sign*(pivot[2][0]-pivot[1][0]),last=sign*(pivot[3][0]-pivot[2][0]);
        if(first<.012f||last<.008f||first>.06f||last>.04f)continue;
        for(int j=2;j<=3;++j)for(int c=1;c<=2;++c)
            if(std::abs(pivot[j][c]-pivot[j-1][c])>.003f)valid=false;
        if(!valid)continue;
        // Center a dorsally offset fingertip pad on its distal phalanx.
        // Use the actual pad envelope, leaving the palm and web fixed.
        float low=1,high=-1;
        int count=0;
        for(const auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None)
            for(size_t i=0;i<part.skin.size();++i)if(part.skin[i].index[0]==bone[3]){
                const auto& p=part.vertices.at(i);
                float x=sign*(p[0]-pivot[3][0]);
                if(x<0||x>.03f)continue;
                float y=p[1]-pivot[3][1];
                low=std::min(low,y);high=std::max(high,y);++count;
            }
        float shift=std::clamp((low+high)*.5f-.0005f,0.f,.0035f);
        if(count>=12&&low<.001f&&high-low>.006f&&high-low<.018f&&shift>0)
            for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None)
                for(size_t i=0;i<part.skin.size();++i){
                    int id=part.skin[i].index[0];
                    if(id!=bone[1]&&id!=bone[2]&&id!=bone[3])continue;
                    auto& p=part.vertices.at(i);
                    float t=std::clamp((sign*(p[0]-pivot[2][0])+.005f)/(last+.005f),0.f,1.f);
                    p[1]-=shift*t*t*(3-2*t);
                }
        std::vector<Node> nodes;
        std::map<std::pair<RigPoint,std::array<float,4>>,int> groups;
        std::set<std::pair<int,int>> edges;
        for(auto& part:rig.parts){
            if(part.attachment!=ExternalPart::Attachment::None)continue;
            auto belongs=[&](const RigWeight& w){
                return w.index[0]==bone[1]||w.index[0]==bone[2]||w.index[0]==bone[3];
            };
            if(std::none_of(part.skin.begin(),part.skin.end(),belongs))continue;
            std::vector<int> index(part.skin.size(),-1);
            for(size_t i=0;i<part.skin.size();++i){
                auto& w=part.skin[i];
                if(!belongs(w))continue;
                std::array<float,4> weights{};float sum=0;
                bool other=false;
                for(int j=0;j<4;++j)if(w.weight[j]>0){
                    int k=0;
                    while(k<4&&w.index[j]!=bone[k])++k;
                    if(k==4){other=true;break;}
                    weights[k]+=w.weight[j];sum+=w.weight[j];
                }
                if(other||std::abs(1.f-sum)>1.e-5f)continue;
                auto p=part.vertices.at(i);
                auto [it,added]=groups.emplace(std::make_pair(p,weights),int(nodes.size()));
                index[i]=it->second;
                if(!added){nodes[it->second].copies.push_back(&w);continue;}
                Node& n=nodes.emplace_back();n.p=p;n.copies.push_back(&w);
                float x=sign*(p[0]-pivot[2][0]);
                n.lower=x<last*.5f?1:2;
                n.mass=weights[n.lower]+weights[n.lower+1];
                n.initial=n.weight=weights[n.lower+1];
                float dist=x-(n.lower==1?0:last);
                // A three-bone blend on the first phalanx can pull a long
                // edge back to the palm as its other end follows the PIP.
                // Free only the palm/MCP pair and retain the PIP influence.
                if(x<-.014f&&x+first<.012f&&x+first>=0&&weights[0]>0&&weights[2]>0){
                    n.lower=0;
                    n.mass=weights[0]+weights[1];
                    n.initial=n.weight=weights[1];
                    dist=x+first;
                }
                if(dist<-.014f||dist>.012f||n.mass<.5f)n.mass=0;
                // Angles in radians, from knuckle to fingertip. Compare a
                // loose grasp, two flexed poses and a closed fist.
                int sample=0;
                for(auto angles:std::array<std::array<float,3>,4>{{
                       {.6f,1.1f,.35f},{.8f,.9f,.65f},{1.f,1.55f,1.1f},{.3f,.5f,.3f}}}){
                    Point q[4];q[0]={sign*p[0],p[1]};
                    Point world{};float total=0;
                    for(int j=1;j<=3;++j){
                        total-=angles[j-1];
                        Point d{sign*(p[0]-pivot[j][0]),p[1]-pivot[j][1]};
                        auto rotate=[](Point d,float angle){
                            float c=std::cos(angle),s=std::sin(angle);
                            return Point{c*d.x-s*d.y,s*d.x+c*d.y};
                        };
                        q[j]=q[j-1]+rotate(d,total)-rotate(d,total+angles[j-1]);
                    }
                    for(int j=0;j<4;++j)world=world+q[j]*weights[j];
                    auto change=q[n.lower+1]-q[n.lower];
                    n.poses[sample++]={world-change*n.weight,change};
                }
            }
            for(size_t j=2;j<part.triangles.size();j+=3)for(int k=0;k<3;++k){
                int a=index.at(part.triangles[j-2+k]),b=index.at(part.triangles[j-2+(k+1)%3]);
                // Pin short edges into the web between digits. The opposite
                // vertex is outside this digit's independent bend tests.
                if((a<0)!=(b<0)){
                    auto& n=nodes[std::max(a,b)];
                    const auto& p=part.vertices.at(part.triangles[j-2+(a<0?k:(k+1)%3)]);
                    float d2=0;
                    for(int c=0;c<3;++c)d2+=(n.p[c]-p[c])*(n.p[c]-p[c]);
                    if(n.lower==0&&d2<.0035f*.0035f)n.mass=0;
                }
                if(a>=0&&b>=0&&a!=b)edges.emplace(std::min(a,b),std::max(a,b));
            }
        }
        // Damped least squares on shared edges. The variable transfers
        // mass only across the nearest hinge. Keep the original blend as
        // a prior and penalize both relative strain and long-edge spikes.
        for(int iter=0;iter<24;++iter){
            for(auto& n:nodes){n.gradient=(n.weight-n.initial)*.08f;n.curvature=.08f;}
            for(auto [i,j]:edges){
                auto& a=nodes[i];auto& b=nodes[j];
                if(!a.mass&&!b.mass)continue;
                float x=a.p[0]-b.p[0],y=a.p[1]-b.p[1],z=a.p[2]-b.p[2];
                float len=std::sqrt(x*x+y*y+z*z);
                if(len<.0002f)continue;
                for(int k=0;k<4;++k){
                    auto& u=a.poses[k];auto& v=b.poses[k];
                    auto d=u.at(a.weight)-v.at(b.weight);
                    float current=std::sqrt(d.dot(d)+z*z);
                    float error=current-len;
                    if(current<1.e-7f||std::abs(error)<.12f*len)continue;
                    float scale=std::clamp(len,.002f,.009f);
                    scale/=std::max(1.f,std::abs(error)/.005f);
                    auto step=[&](Node& n,float projection){
                        float g=projection/(scale*current);
                        n.gradient+=g*(error-std::copysign(.12f*len,error))/scale;
                        n.curvature+=g*g;
                    };
                    step(a,d.dot(u.change));step(b,-d.dot(v.change));
                }
            }
            for(auto& n:nodes)if(n.mass){
                float w=n.weight-.45f*n.gradient/n.curvature;
                if(n.lower==0)w=std::max(w,n.initial);
                n.weight=std::clamp(w,std::max(0.f,n.initial-.35f),std::min(n.mass,n.initial+.35f));
            }
        }
        for(auto& n:nodes)if(n.mass&&std::abs(n.weight-n.initial)>1.e-5f)for(auto w:n.copies){
            std::array<std::pair<float,int>,4> out{};
            for(int j=0;j<4;++j){
                out[j].second=bone[j];
                for(int k=0;k<4;++k)if(w->index[k]==bone[j])out[j].first+=w->weight[k];
            }
            out[n.lower].first=n.mass-n.weight;
            out[n.lower+1].first=n.weight;
            std::sort(out.rbegin(),out.rend());
            for(int j=0;j<4;++j){w->weight[j]=out[j].first;w->index[j]=out[j].first?out[j].second:0;}
        }
    }
    refine(rig,ids,pivots);
}
}
}
