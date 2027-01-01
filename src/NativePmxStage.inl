// Each proxy is an independent child of the imported root. Read the original
// skeleton once, in root space, before publishing any pose to the skin.
struct PmxStageDriver {
    pmx_model::Stage stage;
    pmx_model::Skin skin;
    GripChannels::Mix grip{},wristErrorMm{};
    struct Stream {
        pmx_model::Skin::Part part;
        void *mesh{},*renderer{},*vertices{},*normals{},*tangents{};
        const void *setPoints{},*setNormals{},*setTangents{},*readShape{};
        std::vector<RigPoint> offsets;
    };
    std::map<int,Stream> streams;
    std::vector<RigMatrix> palette;
    size_t count{};
    ExternalFrame timing;
    void *root{},*display{};
    float inherited=1,applied=1;
    const void *world{},*inverse{},*setPose{},*setPosition{},*setRotation{};
    std::vector<void*> carriers,proxies;
    std::vector<RigMatrix> carrier;
    // Probe a weighted point on each hair driver in head space. Measuring
    // the pivot alone misses rotations. Actor travel must not count as Swing.
    struct HairProbe {size_t bone;RigPoint rest{},last{};};
    std::vector<HairProbe> hair;
    float hairPeakMm{},hairDeltaMm{};
    uint64_t hairSamples{};
    void sampleHair(const std::vector<RigMatrix>& pose){
        using C=ExternalCloth;
        auto& h=pose.at(head);
        float peak=0,delta=0;
        for(auto& probe:hair){
            auto world=C::point(pose.at(probe.bone),probe.rest);
            auto relative=C::inverseVector(h,C::sub(world,C::point(h,probe.rest)));
            auto change=C::sub(relative,probe.last);
            peak=std::max(peak,C::dot(relative,relative));
            if(hairSamples)delta=std::max(delta,C::dot(change,change));
            probe.last=relative;
        }
        if(!hair.empty())++hairSamples;
        hairPeakMm=1000*std::sqrt(peak);
        hairDeltaMm=1000*std::sqrt(delta);
    }
    struct Eye {void* native{};RigMatrix bind{};RigPoint original{},pivot{};};
    std::vector<Eye> eyes;
    size_t head{};
    struct Local {
        RigPoint position{};
        std::array<float,4> rotation{};
        bool operator==(const Local&)const=default;
    };
    std::vector<Local> last,next;
    uint64_t updates{},skipped{};
    bool failed{};
    std::string error;
};
void ApplyDisplayScale(void* handle,float scale,float& applied){
    if(scale==applied)return;
    auto node=handleTarget_(handle);
    auto setter=node?On(node,"set_localScale",1):nullptr;
    if(!setter)throw std::runtime_error("Missing external display scale");
    RigPoint value{scale,scale,scale};
    void* args[]{value.data()};
    Call(setter,node,args);
    applied=scale;
}
RigMatrix PmxReadMatrix(const void* method,void* handle){
    auto transform=handleTarget_(handle);
    if(!transform)throw std::runtime_error("Missing PMX carrier transform");
    auto box=Call(method,transform);
    if(!box)throw std::runtime_error("Missing PMX carrier matrix");
    RigMatrix m{};
    std::memcpy(m.data(),unbox_(box),sizeof(m));
    for(float x:m)if(!std::isfinite(x))throw std::runtime_error("Nonfinite PMX carrier matrix");
    return m;
}
float ExternalModelBaseScale(int controllerId)const{
    const auto it=externalDrivers_.find(controllerId);
    if(it==externalDrivers_.end())return 0;
    const auto& d=it->second;
    if(d.failed||d.pmx.failed||d.report.contains("wearMask")||!d.report.contains("externalId"))return 0;
    // FBX is fitted directly to native bones. PMX additionally has a
    // private model root whose scale is invisible to the Stage director.
    return d.pmx.proxies.empty()?1.f:d.pmx.stage.displayScale;
}
void TickPmxStage(PmxStageDriver& p,int frame,GripChannels::Mix grip={},GripDriver* source=nullptr){
    if(p.failed||p.proxies.empty())return;
    using C=ExternalCloth;
    try{
        const auto inverse=PmxReadMatrix(p.inverse,p.root);
        auto raw=[&](void* handle,const RigMatrix& bind){
            return C::compose(C::compose(inverse,PmxReadMatrix(p.world,handle)),bind);
        };
        // Read from the actor, never from the display root we scale. Stage can
        // change its body factor during a fade, a seek or a slot switch.
        for(size_t i=0;i<p.carriers.size();++i)
            p.carrier[i]=raw(p.carriers[i],p.stage.native[i].bind);
        const int torso=p.stage.torso;
        const float inherited=torso>=0?ExternalProportion::inherited(
            p.carrier[p.stage.hips],p.carrier[torso],1,p.inherited):1;
        for(size_t i=0;i<p.carriers.size();++i)
            p.carrier[i]=p.stage.rigid(ExternalProportion::local(p.carrier[i],inherited),p.stage.carrierPivots[i]);
        auto handle=source?GripFrame(*source,grip):std::nullopt;
        if(handle)for(int k=0;k<12;++k)(*handle)[k]*=p.stage.displayScale*inherited;
        auto skin=p.stage.evaluate(p.carrier,pmx_model::Stage::Input::Native,grip,handle?&*handle:nullptr);
        if(skin.size()!=p.stage.pivots.size())throw std::runtime_error("PMX evaluated palette mismatch");
        p.grip=grip;p.wristErrorMm={};
        for(int side=0;side<2;++side){
            int h=p.stage.grip.arms[side].hand;
            if(h<0||grip[side]<=0)continue;
            auto target=C::point(p.carrier[h],p.stage.carrierPivots[h]);
            auto actual=C::mul(C::point(skin[h],p.stage.pivots[h]),p.stage.displayScale);
            auto error=C::sub(actual,target);
            p.wristErrorMm[side]=1000.f*inherited*std::sqrt(C::dot(error,error));
        }
        auto stageLocal=[&](size_t i,const RigMatrix& m,const RigPoint& position){
            auto& value=p.next.at(i);
            value.position=position;
            value.rotation=Scsp::Jacket::rotation(m);
            for(float x:position)if(!std::isfinite(x))throw std::runtime_error("Invalid PMX proxy origin");
            float norm=0.f;
            for(float x:value.rotation)norm+=x*x;
            if(!(norm>.999f&&norm<1.001f))throw std::runtime_error("Invalid PMX proxy rotation");
        };
        for(size_t i=0;i<skin.size();++i)
            stageLocal(i,skin[i],C::point(skin[i],p.stage.pivots[i]));
        // The face owner appends its gaze bones after Stage::bind. Keep only
        // their motion relative to the native head and follow the PMX head.
        for(size_t i=0;i<p.eyes.size();++i){
            const auto& eye=p.eyes[i];
            auto e=p.stage.rigid(ExternalProportion::local(raw(eye.native,eye.bind),inherited),eye.original);
            const auto& h=p.carrier.at(p.head);
            const auto& mapped=skin.at(p.head);
            RigMatrix local{};
            for(int k:{0,4,8}){
                auto axis=C::inverseVector(h,C::col(e,k));
                std::copy(axis.begin(),axis.end(),local.begin()+k);
            }
            local[15]=1;
            auto drift=C::inverseVector(h,C::sub(C::point(e,eye.original),C::point(h,eye.original)));
            auto position=C::point(mapped,C::add(eye.pivot,drift));
            auto delta=C::compose(mapped,local);
            stageLocal(skin.size(),delta,position);
            auto t=C::sub(position,C::point(p.stage.rotation(delta),eye.pivot));
            std::copy(t.begin(),t.end(),delta.begin()+12);
            skin.push_back(e==h?mapped:delta);
        }
        ApplyDisplayScale(p.display,p.stage.displayScale*inherited,p.applied);
        p.inherited=inherited;
        for(size_t i=0;i<p.proxies.size();++i){
            auto& value=p.next[i];
            if(p.updates&&value==p.last[i]){++p.skipped;continue;}
            auto node=handleTarget_(p.proxies[i]);
            if(!node)throw std::runtime_error("Missing PMX stage proxy");
            void* args[]{value.position.data(),value.rotation.data()};
            if(p.setPose)Call(p.setPose,node,args);
            else{Call(p.setPosition,node,args);Call(p.setRotation,node,args+1);}
        }
        p.sampleHair(skin);
        p.palette=std::move(skin);
        p.last.swap(p.next);
        p.timing.commit(frame,p.carrier.at(p.head));
        ++p.updates;
    }catch(const std::exception& ex){
        p.failed=true;p.error=ex.what();Trace("PMX stage pose stopped");Trace(p.error.c_str());
    }catch(...){
        p.failed=true;p.error="PMX stage pose failed";Trace(p.error.c_str());
    }
}
