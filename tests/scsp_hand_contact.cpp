#include "ScspHandContact.hpp"
#include <cassert>

using namespace GakuActors;
using H=Scsp::HandContact;
using V=H::V;
using Q=H::Q;
static RigMatrix at(V v){
    return {1,0,0,0,0,1,0,0,0,0,1,0,v[0],v[1],v[2],1};
}
static void close(V a,V b){assert(H::length(H::sub(a,b))<2e-6f);}
int main(){
    using P=Scsp::Pivots;
    P pivots;
    P::Frame frame{};
    P::Offsets offsets{};
    struct Link{RigMatrix sample;};
    RigPlan plan;
    std::vector<int> ids;
    std::vector<Link> links;
    ExternalRig rig;
    auto& part=rig.parts.emplace_back();
    for(int i=0;i<2;i++){
        float s=i?1.f:-1.f;
        auto add=[&](std::string name,V p){
            int id=int(links.size());
            plan.targets.push_back((i?"Right":"Left")+name);
            plan.bones.push_back({at({}),nullptr});
            ids.push_back(id);
            links.push_back({at(p)});
            if(name.ends_with("3")){
                for(float x:{-.003f,.003f})for(float y:{.005f,.015f})for(float z:{-.003f,.003f}){
                    part.vertices.push_back({x,y,z});
                    RigWeight w{};w.weight[0]=1;w.index[0]=id;part.skin.push_back(w);
                }
            }
        };
        frame[P::LA+i]=at({s*.12f,0,0});
        pivots.bind[P::LA+i]=at({});
        pivots.delta[P::LA+i]={s*.004f,0,0};
        add("Arm",H::xyz(frame[P::LA+i]));add("ForeArm",{s*.23f,-.08f,.12f});
        add("Hand",{s*.08f,.01f,.19f});
        add("HandThumb3",{s*.008f,-.09f,.19f});add("HandIndex3",{s*.012f,.07f,.19f});
        add("HandMiddle3",{s*.012f,.065f,.19f});
    }
    H h;
    for(auto profile:{"PMX","Humanoid","MLTD","CGSS","UMA","SCSP"}){
        rig.profile=profile;
        h.prepare(rig,plan,ids);
        assert(h.ready);
        // The carrier may have an intended gap. Never collapse it on a
        // directly bound mesh, even with opposing palms and straight digits.
        assert(!h.evaluate(links,pivots,frame,offsets,{}).active);
    }
    auto eval=[&]{return h.evaluate(links,pivots,frame,offsets,{});};
    offsets[P::LA]=offsets[P::RA]={.001f,-.002f,0};
    assert(!eval().active);
    offsets[P::LA][0]-=.004f;
    offsets[P::RA][0]+=.004f;
    auto step=eval();
    assert(step.active);
    for(int i=0;i<2;i++){
        auto off=offsets[P::LA+i];
        auto shoulder=H::add(H::add(H::xyz(frame[P::LA+i]),off),pivots.delta[P::LA+i]);
        auto pos=[&](int j){return H::add(H::xyz(links[i*6+j].sample),off);};
        auto move=[&](int j,V v){
            Q q{0,0,0,1};
            step.apply(3*i+j,v,q);
            float sq=0;for(float x:q)sq+=x*x;
            assert(std::abs(sq-1)<1e-5f);
            if(j==2)assert((q==Q{0,0,0,1}));
            return v;
        };
        V e=pos(1),w=pos(2),e1=move(1,e),w1=move(2,w);
        close(move(0,shoulder),shoulder);
        close(move(0,e),e1);close(move(1,w),w1);
        assert(std::abs(H::length(H::sub(shoulder,e1))-H::length(H::sub(shoulder,e)))<1e-6f);
        assert(std::abs(H::length(H::sub(w1,e1))-H::length(H::sub(w,e)))<1e-6f);
        close(H::sub(move(2,pos(4)),move(2,pos(3))),H::sub(pos(4),pos(3)));
        close(w1,H::add(H::xyz(links[i*6+2].sample),{.001f,-.002f,0}));
    }
    assert(!h.evaluate(links,pivots,frame,offsets,{.001f,0}).active);
    assert(!h.evaluate(links,pivots,frame,offsets,{0,.001f}).active);
    // Wide opposing thumbs can collide before the wrists reach the carrier.
    // Use only the available clearance, never push a separating pair apart.
    links[3].sample[12]=-.002f;links[9].sample[12]=.002f;
    V drift{.008f,0,0};
    float limit=h.safeWeight(links,drift,drift,.1f);
    assert(limit>.70f&&limit<.72f);
    assert(h.safeWeight(links,drift,H::mul(drift,-1),.1f)==1);
    // Distal contact is not confined to the three gesture landmarks.
    // Build both optional pads through the real bind/weight path.
    {
        auto all=rig; auto extended=plan;auto mapped=ids;
        auto full=links;
        for(int s=0;s<2;s++)for(int f=3;f<5;f++){
            int id=int(full.size());
            full.push_back({at({(s?1.f:-1.f)*(f==4?.002f:.01f),.07f,.19f})});
            extended.targets.push_back(std::string(s?"RightHand":"LeftHand")+H::distal[f]);
            extended.bones.push_back({at({}),nullptr});
            mapped.push_back(id);
            for(int j=0;j<8;++j){
                auto w=part.skin[j];w.index[0]=id;
                all.parts[0].skin.push_back(w);
                all.parts[0].vertices.push_back(part.vertices[j]);
            }
        }
        H five;five.prepare(all,extended,mapped);
        assert(five.ready&&!five.pads[1][4].local.empty());
        full[3].sample[12]=-.008f;full[9].sample[12]=.008f;
        assert(five.safeWeight(full,drift,drift,.1f)==1);
        float outer=five.safeWeight(full,drift,drift,.1f,true);
        assert(outer>.68f&&outer<.70f);
        full[14].sample[12]=.001f;full[12].sample[12]=-.001f;
        assert(five.safeWeight(full,drift,drift,.1f,true)<outer);
        // Parallel hands. Undo a clearly measured narrowing without
        // applying the rule to authored overlap, a pinch or a crossing.
        H::Reference ref{};
        for(int s=0;s<2;s++){
            float sign=s?1.f:-1.f;
            ref.wrist[s]={sign*.025f,0,0};
            for(int f=0;f<5;f++){
                auto x=sign*(f==0?.004f:.015f);
                full[five.pads[s][f].link].sample=at({x,.1f,0});
                if(f<3)ref.tips[s][f]={x,.1f,0};
            }
        }
        V inward{-.006f,0,0};
        assert(five.compression(full,ref,inward,.1f)>0);
        assert(five.compression(full,ref,{},.1f)==0);
        assert(five.compression(full,ref,drift,.1f)==0);
        std::swap(full[13],full[15]);
        assert(five.compression(full,ref,inward,.1f)==0);
        std::swap(full[13],full[15]);
        ref.tips[0][1][1]*=-1;
        assert(five.compression(full,ref,inward,.1f)==0);
    }
    links[3].sample[12]=-.008f;links[9].sample[12]=.008f;
    // Crossed, depth-separated fingers keep their signed native order.
    std::swap(links[4],links[10]);links[4].sample[14]+=.009f;
    auto crossed=eval();
    assert(crossed.active);
    V tip[2];
    for(int k=0;k<2;k++){
        Q q{};
        tip[k]=H::add(H::xyz(links[k*6+4].sample),offsets[P::LA+k]);
        crossed.apply(k*3+2,tip[k],q);
    }
    close(H::sub(tip[1],tip[0]),H::sub(H::xyz(links[10].sample),H::xyz(links[4].sample)));
    assert(tip[0][0]>tip[1][0]);
    links[10].sample[12]+=.25f;assert(!eval().active);
    assert(H::segment("LeftForeArm_Roll_H")==1&&H::segment("RightHandIndex3")==5);
    assert(H::segment("LeftShoulder")==-1&&H::segment("RightArmSleeve1_S")==3);
    H::Arm arms[2]{{{0,0,0},{0,.2f,0},{0,.4f,0}},{{0,0,0},{.1f,0,0},{.1f,.1f,0}}};
    assert(!H::solve(arms,{0,.04f,0},1).active);
    arms[0].wrist=arms[0].elbow;assert(!H::solve(arms,{.01f,0,0},1).active);
    ids[1]=-1;h.prepare(rig,plan,ids);assert(!h.ready&&!eval().active);
    ids[1]=1;
    // A missing distal surface must not advertise a ready adapter.
    part.vertices.pop_back();part.skin.pop_back();
    h.prepare(rig,plan,ids);assert(!h.ready&&!eval().active);
}
