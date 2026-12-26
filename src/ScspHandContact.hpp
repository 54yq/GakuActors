#pragma once
#include "ExternalScspPose.hpp"

namespace GakuActors {
// Input is an already fitted skeleton. The only translation we undo is
// differential drift introduced by an adapter, never an authored hand gap.
struct NativeArmFit {
    using V=RigPoint;
    using P=Scsp::Pivots;
    using Q=P::Rotation;
    static float dot(V a,V b){return SkinLight::dot(a,b);}
    static V add(V a,V b,float k=1){for(int i=0;i<3;i++)a[i]+=k*b[i];return a;}
    static V sub(V a,V b){return add(a,b,-1);}
    static V mul(V a,float k){return add({},a,k);}
    static V cross(V a,V b){
        return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
    }
    static float length(V a){return std::sqrt(dot(a,a));}
    static V xyz(const RigMatrix& m){return {m[12],m[13],m[14]};}
    static V point(const RigMatrix& m,V p){return add(xyz(m),P::vector(m,p));}
    static float ramp(float a,float b,float x){return SkinLight::smooth((x-a)/(b-a));}
    struct Transform {
        V from{},to{};
        Q rot{0,0,0,1};
        bool aim(V a,V b){
            V v=cross(a,b);
            float w=length(a)*length(b)+dot(a,b);
            float n=std::sqrt(w*w+dot(v,v));
            if(!(n>1e-8f&&w/n>.995f))return false;
            rot={v[0]/n,v[1]/n,v[2]/n,w/n};
            return true;
        }
        void apply(V& p,Q& q)const{
            V u{rot[0],rot[1],rot[2]},v{q[0],q[1],q[2]};
            V t=mul(cross(u,sub(p,from)),2);
            p=add(add(add(to,sub(p,from)),t,rot[3]),cross(u,t));
            auto r=add(add(cross(u,v),u,q[3]),v,rot[3]);
            q={r[0],r[1],r[2],rot[3]*q[3]-dot(u,v)};
        }
    };
    struct Arm {V shoulder,elbow,wrist;};
    struct Step {
        Transform upper,lower;
        V shift{};
        bool solve(const Arm& arm,V delta){
            const auto& [a,e,w]=arm;
            V u=sub(e,a),v=sub(w,e),target=add(w,delta),line=sub(target,a);
            float l=length(u),r=length(v),d=length(line);
            // On a reach limit, keep bone lengths and leave the rest of
            // the error unresolved. Never flip the bend to reach a point.
            if(!(l>1e-4f&&r>1e-4f&&d>std::abs(l-r)&&d<l+r))return false;
            V axis=mul(line,1/d),pole=add(u,axis,-dot(u,axis));
            float projection=(l*l-r*r+d*d)/(2*d);
            float height2=l*l-projection*projection;
            float n=length(pole);
            if(!(n>.015f*l&&height2>0))return false;
            V next=add(add(a,axis,projection),pole,std::sqrt(height2)/n);
            upper.from=upper.to=a;
            lower.from=e;lower.to=next;
            shift=delta;
            return upper.aim(u,sub(next,a))&&lower.aim(v,sub(target,next));
        }
    };
    struct Adjustment {
        Step step[2]{};
        std::array<float,2> shiftMm{};
        bool active{};
        void apply(int segment,V& p,Q& q)const{
            if(!active||segment<0)return;
            auto& s=step[segment/3];
            switch(segment%3){
            case 0:s.upper.apply(p,q);break;
            case 1:s.lower.apply(p,q);break;
            case 2:p=add(p,s.shift);break; // whole palm and all digits retain the native rotation
            }
        }
    };
    static int segment(const std::string& key){
        for(int k=0;k<2;k++){
            std::string side=k?"Right":"Left";
            if(key.starts_with(side+"Arm"))return k*3;
            if(key.starts_with(side+"ForeArm"))return k*3+1;
            if(key.starts_with(side+"Hand"))return k*3+2;
        }
        return -1;
    }
    // Close hands amplify small shoulder errors. Use the *native* distal
    // joints to fade in, independent of mesh proportions and contact intent.
    struct Reference {
        V wrist[2]{},tips[2][3]{};
        float weight()const{
            float span=0;
            for(int k=0;k<2;k++)span+=.5f*length(sub(tips[k][1],wrist[k]));
            if(!(span>1e-4f))return 0;
            float farthest=0;
            for(int f=0;f<3;f++){
                float d=length(sub(tips[1][f],tips[0][f]));
                if(!std::isfinite(d))return 0;
                farthest=std::max(farthest,d);
            }
            return 1-ramp(.52f,.80f,farthest/span);
        }
    };
    static float mobility(const Arm& a){
        V u=sub(a.elbow,a.shoulder),v=sub(a.wrist,a.elbow);
        float l=length(u),r=length(v);
        if(!(l>1e-4f&&r>1e-4f))return 0;
        return ramp(.08f,.32f,length(cross(u,v))/(l*r));
    }
    static Adjustment solve(const Arm (&arms)[2],V difference,float mix){
        if(!(mix>0&&length(difference)>1e-6f))return {};
        float span=std::min(length(sub(arms[0].elbow,arms[0].shoulder)),length(sub(arms[1].elbow,arms[1].shoulder)));
        if(!(span>1e-4f))return {};
        float weight=mix*std::min(mobility(arms[0]),mobility(arms[1]));
        V delta=mul(difference,std::min(.5f*weight,.075f*span/length(difference)));
        Adjustment out;
        for(int it=0;it<10&&length(delta)>1e-6f;it++){
            if(out.step[0].solve(arms[0],delta)&&out.step[1].solve(arms[1],mul(delta,-1))){
                out.shiftMm.fill(length(delta)*1000);
                out.active=true;
                return out;
            }
            delta=mul(delta,.5f);
        }
        return {};
    }
};
}

namespace GakuActors::Scsp {
// Only rigs that introduce per-arm offsets have private pose proxies.
// PMX and directly bound FBX already have native wrists and do not need IK.
struct HandContact:NativeArmFit {
    struct Pad {size_t link{};std::vector<V> local;V center{};};
    static constexpr const char* distal[]={"Thumb3","Index3","Middle3","Ring3","Pinky3"};
    static constexpr int padCount=5;
    Pad pads[2][padCount];
    V palmLocal[2]{};
    size_t elbows[2]{},hands[2]{};
    bool ready{};
    void prepare(const ExternalRig& rig,const RigPlan& plan,const std::vector<int>& links){
        ready=false;
        if(links.size()!=plan.targets.size()||links.size()!=plan.bones.size())return;
        auto find=[&](const std::string& name)->int{
            auto it=std::find(plan.targets.begin(),plan.targets.end(),name);
            if(it==plan.targets.end())return -1;
            int i=int(it-plan.targets.begin());
            return links[i]<0?-1:i;
        };
        for(int s=0;s<2;s++){
            std::string side=s?"Right":"Left";
            int e=find(side+"ForeArm"),w=find(side+"Hand");
            if(e<0||w<0||find(side+"Arm")<0)return;
            elbows[s]=links[e];hands[s]=links[w];
            palmLocal[s]=P::vector(plan.bones[w].bind,{0,-1,0});
            for(int f=0;f<padCount;f++){
                auto& pad=pads[s][f];
                pad={};
                int i=find(side+"Hand"+distal[f]);
                if(i<0){if(f<3)return;continue;}
                pad.link=links[i];
                std::set<V> unique;
                for(auto& part:rig.parts){
                    if(part.attachment!=ExternalPart::Attachment::None||part.skin.size()!=part.vertices.size())continue;
                    for(size_t j=0;j<part.skin.size();++j){
                        auto& skin=part.skin[j];
                        if(skin.index[0]==i&&skin.weight[0]>.5f)unique.insert(part.vertices[j]);
                    }
                }
                if(unique.size()<8||unique.size()>512){if(f<3)return;continue;}
                for(auto p:unique){
                    auto q=point(plan.bones[i].bind,p);
                    pad.local.push_back(q);
                    pad.center=add(pad.center,q);
                }
                pad.center=mul(pad.center,1.f/float(unique.size()));
            }
        }
        ready=true;
    }

    // Keep the existing adapter's exclusion zone for glancing, crossed,
    // closed and turned-away hands. This test only vetoes a correction.
    // No pad position here is ever used as a target.
    template<class Links>
    float eligibility(const Links& links,const Arm (&arms)[2],const P::Offsets& offsets)const{
        V p[2][3];
        float span=0;
        for(int s=0;s<2;s++){
            for(int f=0;f<3;f++){
                const auto& pad=pads[s][f];
                if(pad.local.empty())return 0;
                p[s][f]=add(point(links[pad.link].sample,pad.center),offsets[P::LA+s]);
            }
            span+=.5f*length(sub(p[s][1],arms[s].wrist));
        }
        if(!(span>.05f&&span<.25f))return 0;
        float width=length(sub(arms[1].wrist,arms[0].wrist))/span;
        if(!(width>.08f&&width<2.6f))return 0;
        bool parallel=width<.8f;
        float mix=parallel?1-ramp(.42f,.65f,width):ramp(.8f,1.2f,width);
        if(parallel){
            V a=sub(p[0][1],arms[0].wrist),b=sub(p[1][1],arms[1].wrist);
            mix*=ramp(.78f,.94f,dot(a,b)/(span*span));
        }
        for(int s=0;s<2;s++){
            V inward=sub(arms[1-s].wrist,arms[s].wrist);
            V reach=sub(p[s][1],arms[s].wrist);
            if(parallel){
                reach=P::vector(links[hands[s]].sample,palmLocal[s]);
                V across=sub(p[1-s][1],p[s][1]);
                float scale=length(reach)*length(across);
                if(!(scale>1e-7f))return 0;
                mix*=ramp(.45f,.75f,dot(reach,across)/scale);
            }else{
                mix*=ramp(.86f,1.f,length(sub(p[s][0],arms[s].wrist))/span);
            }
            float scale=length(inward)*length(reach);
            if(!(scale>1e-7f))return 0;
            mix*=ramp(.45f,.70f,dot(inward,reach)/scale);
        }
        for(int f=0;f<3;f++){
            float d=length(sub(p[1][f],p[0][f]))/span;
            if(!(d>.001f&&d<.55f))return 0;
            mix*=1-(parallel?ramp(.41f,.54f,d):f==0?ramp(.24f,.33f,d):ramp(.31f,.43f,d));
            if(f==1)mix*=ramp(.105f,.17f,d);
        }
        // Keep the full native delta for clear matches. Fade to identity
        // before reaching the boundary rather than switching between poses.
        return parallel?ramp(.06f,.20f,mix):ramp(0,.12f,mix);
    }
    static V support(const Pad& p,const RigMatrix& m,V dir){
        V local{dot(dir,{m[0],m[1],m[2]}),dot(dir,{m[4],m[5],m[6]}),dot(dir,{m[8],m[9],m[10]})};
        float high=-1e30f;V best{};
        for(auto v:p.local){
            float d=dot(v,local);
            if(d>high){high=d;best=v;}
        }
        return point(m,best);
    }
    struct Plane {V normal{};float gap=-1e30f;};
    template<class Links>
    Plane separation(const Links& links,int finger,V drift,float span,float enough)const{
        const auto& l=pads[0][finger];const auto& r=pads[1][finger];
        const auto& a=links[l.link].sample;const auto& b=links[r.link].sample;
        V axis=add(sub(point(b,r.center),point(a,l.center)),drift);
        Plane best;
        for(int i=0;i<20;i++){
            float n=length(axis);
            if(!(n>1e-7f))break;
            axis=mul(axis,1/n);
            V edge=add(sub(support(r,b,mul(axis,-1)),support(l,a,axis)),drift);
            float d=dot(edge,axis);
            if(d>best.gap)best={axis,d};
            if(best.gap>=enough)break;
            axis=add(axis,add(edge,axis,-d),6.f/(span*(1+i*.5f)));
        }
        return best;
    }
    // A wider imported pad may touch sooner than the native one. Limit
    // travel along the requested path only. Never reverse it or add a push.
    template<class Links>
    float safeWeight(const Links& links,V drift,V difference,float span,bool checkOuter=false)const{
        float weight=1;
        for(int f=0;f<(checkOuter?padCount:3);f++){
            if(pads[0][f].local.empty()||pads[1][f].local.empty())return 0;
            // The outer digits have more mixed skinning at the distal crease.
            float margin=(f<3?.003f:.005f)*span;
            auto [normal,gap]=separation(links,f,drift,span,length(difference)+margin);
            if(gap<-span)return 0;
            float closing=dot(normal,difference);
            if(closing>0)weight=std::min(weight,std::max(0.f,(gap-margin)/closing));
        }
        return weight;
    }
    // A narrow two-hand pose may fail the normal gesture gate precisely
    // because the shoulder offsets have compressed it. Recover only the
    // measured differential drift, with no contact target or extra travel.
    template<class Links>
    float compression(const Links& links,const Reference& ref,V drift,float span)const{
        V axis=sub(ref.wrist[1],ref.wrist[0]);
        float width=length(axis),travel=length(drift);
        if(!(span>.05f&&span<.25f&&width>.08f*span&&width<.8f*span&&travel>1e-6f))return 0;
        axis=mul(axis,1/width);
        V a=sub(ref.tips[0][1],ref.wrist[0]),b=sub(ref.tips[1][1],ref.wrist[1]);
        float alignment=length(a)*length(b);
        if(!(alignment>1e-7f))return 0;
        float pose=ramp(.8f,.6f,width/span)*ramp(.85f,.96f,dot(a,b)/alignment)
                  *ramp(.75f,.95f,-dot(axis,drift)/travel);
        if(!(pose>0))return 0;
        for(int f=0;f<padCount;f++){
            const auto& left=pads[0][f];const auto& right=pads[1][f];
            if(left.local.empty()||right.local.empty())return 0;
            V d=sub(xyz(links[right.link].sample),xyz(links[left.link].sample));
            pose*=ramp(0,.05f,dot(axis,add(d,drift))/span);
        }
        if(!(pose>0))return 0;
        float best=0;
        for(int f=0;f<padCount;f++){
            auto before=separation(links,f,drift,span,0);
            if(!(before.gap<0&&before.gap>-span&&dot(before.normal,drift)<0))continue;
            auto native=separation(links,f,{},span,0);
            float loss=std::min(native.gap-before.gap,-dot(before.normal,drift));
            float evidence=ramp(.01f,.03f,loss/span)*ramp(.015f,.04f,-before.gap/span)
                          *ramp(.7f,.95f,dot(before.normal,axis))*ramp(.8f,.95f,dot(before.normal,native.normal));
            best=std::max(best,evidence);
        }
        return pose*best;
    }
    // Unshifted distal skin in the carrier pose. Only counter penetration
    // that the adapter deepened, bounded by its actual normal displacement.
    // A separating plane, reversed order or an ambiguous crossing vetoes it.
    template<class Links>
    V clearance(const Links& links,const Reference& ref,V drift)const{
        V across=sub(ref.wrist[1],ref.wrist[0]);
        float width=length(across);
        if(!(width>1e-5f))return {};
        across=mul(across,1/width);
        float span=.5f*(length(sub(ref.tips[0][1],ref.wrist[0]))+length(sub(ref.tips[1][1],ref.wrist[1])));
        float facing=1;
        for(int f=0;f<3;f++){
            V d=sub(ref.tips[1][f],ref.tips[0][f]);
            if(!(length(d)>.02f*span))return {};
            facing=std::min(facing,ramp(.5f,.75f,dot(across,d)/length(d)));
        }
        if(!(facing>0))return {};
        V moved{};
        for(int f=0;f<3;f++){
            const auto& l=pads[0][f];const auto& r=pads[1][f];
            if(l.local.empty()||r.local.empty())continue;
            const auto& a=links[l.link].sample;const auto& b=links[r.link].sample;
            auto center=sub(point(b,r.center),point(a,l.center));
            if(!(length(center)>.02f*span&&length(center)<.30f*span))continue;
            auto [best,gap]=separation(links,f,{},span,0);
            float loss=-dot(best,drift);
            if(!(gap<0&&gap>-.055f*span&&loss>0))continue;
            float amount=std::min({-gap*1.12f,loss,.035f*span});
            amount*=facing*ramp(.055f,.035f,-gap/span)*ramp(.30f,.22f,length(center)/span);
            if(amount>length(moved))moved=mul(best,amount);
        }
        return moved;
    }
    template<class Links>
    Adjustment evaluate(const Links& links,const Pivots& pivots,const Pivots::Frame& frame,
                        const Pivots::Offsets& offsets,const std::array<float,2>& grip)const{
        if(!ready||grip[0]>0||grip[1]>0)return {};
        V drift=sub(offsets[P::RA],offsets[P::LA]);
        if(!(length(drift)>1e-6f))return {};
        Arm arms[2];Reference ref;
        for(int k=0;k<2;k++){
            int joint=P::LA+k;
            V shift=offsets[joint];
            V center=P::vector(frame[joint],P::vector(pivots.bind[joint],pivots.delta[joint]));
            ref.wrist[k]=xyz(links[hands[k]].sample);
            arms[k]={add(add(xyz(frame[joint]),shift),center),add(xyz(links[elbows[k]].sample),shift),add(ref.wrist[k],shift)};
            for(int f=0;f<3;f++)ref.tips[k][f]=xyz(links[pads[k][f].link].sample);
        }
        float close=ref.weight();
        if(!(close>0))return {};
        float span=.5f*(length(sub(ref.tips[0][1],ref.wrist[0]))+length(sub(ref.tips[1][1],ref.wrist[1])));
        float gesture=close*eligibility(links,arms,offsets);
        float mix=gesture;
        // Protect all five pads when extending the original correction.
        // Do not back off an existing fit just to separate the outer tips:
        // doing so can move the rest of the hand deeper into the other palm.
        if(gesture<close){
            float recover=close*compression(links,ref,drift,span);
            if(recover>gesture)
                mix=std::max(gesture,std::min(recover,safeWeight(links,drift,drift,span,true)));
        }
        if(!(mix>0))return {};
        V difference=add(drift,clearance(links,ref,drift),-gesture/mix);
        return solve(arms,difference,std::min(mix,safeWeight(links,drift,difference,span)));
    }
};
}
