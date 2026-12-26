// Only the imported meshes receive these palettes. Unity's live skeleton,
// animation graph and the Motion/Burst watchdog continue to run unmodified.
struct ExternalHold {
    struct Bone {void *live,*copy;};
    struct Draw {void *renderer,*live,*copy;bool swapped{};};
    ExternalPause::Pose pose;
    std::vector<void*> controls;
    std::vector<Bone> bones;
    std::vector<Draw> draws;
    const void *world{},*rotation{},*write{},*scale{},*resize{},*bind{};
    bool failed{};
};
void SetHoldPalette(ExternalHold& h,bool freeze){
    for(auto& d:h.draws){
        if(d.swapped==freeze)continue;
        auto renderer=handleTarget_(d.renderer);
        void* values[]{handleTarget_(freeze?d.copy:d.live)};
        if(!renderer||!values[0])throw std::runtime_error("Lost external palette");
        Call(h.bind,renderer,values);
        d.swapped=freeze;
    }
}
void CaptureHoldPalette(ExternalHold& h){
    if(h.draws.empty())return;
    auto scale=[&](void* obj){
        auto box=Call(h.scale,obj);
        if(!box)throw std::runtime_error("Missing external bone scale");
        RigPoint v;std::memcpy(v.data(),unbox_(box),sizeof(v));
        return v;
    };
    auto root=handleTarget_(h.controls.front());
    if(!root)throw std::runtime_error("Lost external root");
    const auto base=scale(root);
    for(auto& b:h.bones){
        auto node=handleTarget_(b.live),copy=handleTarget_(b.copy);
        if(!node||!copy)throw std::runtime_error("Lost external bone");
        auto p=ExternalCloth::col(PmxReadMatrix(h.world,b.live),12);
        auto s=scale(node);
        for(int k=0;k<3;++k){
            if(!std::isfinite(base[k])||std::abs(base[k])<1e-6f||!std::isfinite(s[k]))
                throw std::runtime_error("Invalid external bone scale");
            s[k]/=base[k];
        }
        auto box=Call(h.rotation,node);
        if(!box)throw std::runtime_error("Missing external bone rotation");
        std::array<float,4> q;std::memcpy(q.data(),unbox_(box),sizeof(q));
        void* args[]{p.data(),q.data(),s.data()};
        Call(h.write,copy,args);Call(h.resize,copy,args+2);
    }
    SetHoldPalette(h,true);
}
bool HoldExternal(ExternalHold& h,const ExternalPause::Key* key,GripChannels::Mix grip){
    if(h.controls.empty())return false;
    try{
        if(key&&!h.failed){
            if(h.pose.reuse(*key,grip,h.controls.size(),[&](size_t i){
                return PmxReadMatrix(h.world,h.controls[i]);
            }))return true;
            CaptureHoldPalette(h);
        }else if(h.pose.key||h.failed){
            h.pose.release();
            SetHoldPalette(h,false);
        }
    }catch(...){
        h.pose.release();
        if(!h.failed)Trace("External pause unavailable, restoring live skin");
        h.failed=true;
        for(auto& d:h.draws)if(d.swapped)try{
            auto renderer=handleTarget_(d.renderer);
            void* args[]{handleTarget_(d.live)};
            if(renderer&&args[0]){Call(h.bind,renderer,args);d.swapped=false;}
        }catch(...){} // Retry remaining handles on the next tick.
    }
    return false;
}
