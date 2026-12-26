#pragma once
#include "PmxStage.hpp"
#include "PmxMotion.hpp"

namespace GakuActors::pmx_model {
// PMX performs blend shapes and weighted transforms in model units. Applying
// a new unit to every operand before the multiply loses low bits in BDEF.
// Keep the full input precision until the final Unity float3 conversion.
struct Skin {
    using C=ExternalCloth;
    using V=RigPoint;
    using M=RigMatrix;
    SourceTables tab;
    V axis{};
    float unit{};
    std::vector<int> anchor;
    bool prepare(SourceTables& source,const ExternalRig& rig,const RigPlan& plan,
                 const Stage& stage,float scale){
        if(source.positions.empty()||source.skinTypes[3]||source.skinTypes[4])return false;
        for(auto& w:source.weights){
            float total=0;
            for(auto x:w.weight)total+=x;
            if(std::abs(total-1.f)>=.001f)return false;
        }
        tab=std::move(source);
        unit=scale;axis={float(rig.x),1,float(rig.z)};
        int head=-1;
        for(size_t i=0;i<plan.targets.size();++i)if(plan.targets[i]=="Head")head=int(i);
        for(size_t i=0;i<plan.targets.size();++i){
            bool eye=plan.targets[i]=="LeftEye"||plan.targets[i]=="RightEye";
            anchor.push_back(eye?head:i<stage.secondary.size()&&stage.secondary[i]?stage.parents[i]:-1);
        }
        return true;
    }
    V toGame(V p)const{
        for(int j=0;j<3;++j)p[j]*=unit*axis[j];
        return p;
    }
    V toModel(V p)const{
        for(int j=0;j<3;++j)p[j]=p[j]*axis[j]/unit;
        return p;
    }
    MotionPose motion(const Stage& stage,const std::vector<M>& skin)const{
        std::map<int,M> keys;
        for(int i:stage.order){
            if(i>=int(stage.joint.size())||stage.joint[i]<0||i==stage.hips)continue;
            auto p=stage.parents.at(i);
            auto m=Stage::relative(Stage::rotation(skin.at(p)),Stage::rotation(skin.at(i)));
            if(m==Stage::eye)continue;
            for(int c=0;c<3;++c)for(int r=0;r<3;++r)m[c*4+r]*=axis[r]*axis[c];
            keys.emplace(stage.joint[i],m);
        }
        return pose(tab,keys);
    }
    struct Part {
        size_t index{};
        std::vector<RigWeight> controls;
        std::vector<int> source;
        std::vector<RigMorph> extra;
        std::vector<V> normals;
        std::vector<C::Panel::T> tangents;
        std::vector<std::string> channels;
    };
    Part partition(size_t i,const ExternalPart& part,const std::vector<int>& extra)const{
        Part out;
        out.index=i;out.controls=part.skin;
        size_t count=tab.sourceIndices.at(i).size();
        for(size_t j=0;j<count;++j)out.source.push_back(int(j));
        out.source.insert(out.source.end(),extra.begin(),extra.end());
        if(out.controls.size()!=out.source.size())throw std::runtime_error("PMX face layout");
        auto& original=tab.authored.at(i);
        for(auto& shape:part.morphs){
            out.channels.push_back(shape.name);
            if(std::none_of(original.begin(),original.end(),[&](auto& s){return s.name==shape.name;}))
                out.extra.push_back(shape);
        }
        return out;
    }
    static V direction(const RigWeight& w,const std::vector<M>& skin,V u){
        V v{};
        for(int k=0;k<4;++k)if(w.weight[k]>0){
            auto m=Stage::rotation(skin.at(w.index[k]));
            v=C::add(v,C::mul(BdefPose::transform(u,m),w.weight[k]));
        }
        return v;
    }
    void draw(const Part& part,const MotionPose& frame,const std::vector<M>& skin,int hips,
              const std::map<std::string,float>& morphs,const std::vector<V>& offsets,
              V* output,V* normals=nullptr,C::Panel::T* tangents=nullptr)const{
        std::vector<std::pair<const RigPoint*,float>> authored,extra;
        auto collect=[&](const auto& shapes,auto& active){
            for(auto& s:shapes){
                auto it=morphs.find(s.name);
                if(it==morphs.end()||!it->second)continue;
                if(s.delta.size()<tab.sourceIndices.at(part.index).size())throw std::runtime_error("PMX morph layout");
                active.emplace_back(s.delta.data(),it->second);
            }
        };
        collect(tab.authored.at(part.index),authored);collect(part.extra,extra);
        auto& ids=tab.sourceIndices.at(part.index);
        const auto& world=skin.at(hips);
        for(size_t j=0;j<part.source.size();++j){
            int source=part.source[j],id=ids.at(source);
            auto p=tab.positions.at(id);
            for(auto [d,w]:authored)p=C::add(p,C::mul(d[source],w));
            auto v=BdefPose::transform(toGame(frame.deform(p,tab.weights.at(id))),world);
            auto& weight=part.controls[j];
            // Swing and gaze contribute their displacement relative to the
            // source body. A rigid head rotation must never be applied twice.
            for(int k=0;k<4;++k)if(weight.weight[k]>0){
                int b=weight.index[k],a=anchor.at(b);
                if(a<0||skin.at(b)==skin.at(a))continue;
                auto base=toGame(p);
                auto residual=C::sub(BdefPose::transform(base,skin[b]),BdefPose::transform(base,skin[a]));
                v=C::add(v,C::mul(residual,weight.weight[k]));
            }
            V delta=offsets.empty()?V{}:offsets.at(j);
            for(auto [d,w]:extra)delta=C::add(delta,C::mul(d[source],w));
            if(delta!=V{})v=C::add(v,direction(weight,skin,delta));
            output[j]=v;
            if(normals)normals[j]=C::unit(direction(weight,skin,normals[j]));
            if(tangents){
                auto& t=tangents[j];
                auto u=C::unit(direction(weight,skin,{t[0],t[1],t[2]}));
                std::copy(u.begin(),u.end(),t.begin());
            }
        }
    }
};
}
