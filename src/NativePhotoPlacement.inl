// Included inside NativeApi. Photography's native layout locators are inputs
// to its animation job, so they are the source of truth for game-owned actors.
struct ScenePoseTarget {
    void* actor{};
    void* placement{};
    int slot{-1},placementId{};
};

ScenePoseTarget ResolveScenePoseTarget(const SceneActor& expected) {
    void* actor=ResolveScenePoseActor(expected);
    if(!actor){notice="人物身份或场景已变化，请重新扫描";return {};}
    if(!photoPose_||expected.owned)return {actor};
    try {
        void* presenter=nullptr;
        for(void* candidate:Objects(Class("Campus.Photography","Photography3DPresenter"))) {
            if(!UnityObjectAlive(candidate)||!Bool(GameObject(candidate),"get_activeInHierarchy")||
                ObserveActorScene(candidate).owner!="Photography")continue;
            if(presenter)throw std::runtime_error("拍摄场景中存在多个活动界面");
            presenter=candidate;
        }
        if(!presenter)throw std::runtime_error("拍摄界面尚未就绪");
        // DMM 2026-11-08: TryRebuildActorAsync projects _actors in place
        // into SetupActor; its array index is distinct from the manager index.
        const auto field=FindField(objectClass_(presenter),"_actors");
        if(!field||!fieldValue_||typeCode_(fieldType_(field))!=0x1d)
            throw std::runtime_error("拍摄人物列表类型不匹配");
        Pin actors(*this,fieldValue_(field,presenter));
        if(!actors.Get()||objectClass_(actors.Get())!=fromType_(fieldType_(field))||arrayLength_(actors.Get())>64)
            throw std::runtime_error("拍摄人物列表尚未就绪");
        const auto getSlot=Method(objectClass_(presenter),"GetPhotographyActor",1,false,{8});
        void* slotType=Class("Campus.Photography","PhotographyActor");
        if(!getSlot||!slotType||fromType_(result_(getSlot))!=slotType)
            throw std::runtime_error("拍摄人物位置接口不匹配");
        int slot=-1;
        const auto count=static_cast<int>(arrayLength_(actors.Get()));
        for(int i=0;i<count;++i) {
            void* args[]{&i};
            Pin candidate(*this,Call(getSlot,presenter,args));
            if(!candidate.Get()||Call(On(candidate.Get(),"get_Actor"),candidate.Get())!=actor)continue;
            if(slot>=0)throw std::runtime_error("人物占用多个拍摄位置");
            slot=i;
        }
        if(slot<0)throw std::runtime_error("人物没有原生拍摄位置");

        Pin layout(*this,Call(On(presenter,"get_CurrentSceneLayout"),presenter));
        if(!UnityObjectAlive(layout.Get())||ClassName(objectClass_(layout.Get()))!="Campus.Common.CampusPhotographySceneLayout"||
            !Bool(GameObject(layout.Get()),"get_activeInHierarchy"))
            throw std::runtime_error("拍摄布局尚未就绪");
        Pin actorLayout(*this,Call(On(layout.Get(),"get_ActorLayout"),layout.Get()));
        if(!UnityObjectAlive(actorLayout.Get())||ClassName(objectClass_(actorLayout.Get()))!="Campus.Common.CampusActorLayout")
            throw std::runtime_error("拍摄人物布局类型不匹配");
        const auto getTransforms=On(actorLayout.Get(),"GetDataTransforms");
        if(!getTransforms||typeCode_(result_(getTransforms))!=0x1d)
            throw std::runtime_error("拍摄布局位置接口不匹配");
        Pin transforms(*this,Call(getTransforms,actorLayout.Get()));
        if(!transforms.Get()||objectClass_(transforms.Get())!=fromType_(result_(getTransforms)))
            throw std::runtime_error("拍摄布局位置类型不匹配");
        const auto length=arrayLength_(transforms.Get());
        if(length>64||static_cast<uintptr_t>(slot)>=length)
            throw std::runtime_error("拍摄布局位置索引无效");
        // Same Unity x64 reference-array layout as Objects().
        const auto entries=reinterpret_cast<void* const*>(static_cast<char*>(transforms.Get())+4*sizeof(void*));
        void* placement=entries[slot];
        void* transformClass=Class("UnityEngine","Transform");
        if(!UnityObjectAlive(placement)||!transformClass||!assignable_(transformClass,objectClass_(placement))||
            std::count(entries,entries+length,placement)!=1)
            throw std::runtime_error("无法唯一确认拍摄人物位置");
        return {actor,placement,slot,Int(placement,"GetInstanceID")};
    } catch(const std::exception& e) {
        notice=e.what();
        return {};
    }
}

bool SetScenePlacement(const ScenePoseTarget& target,const float* position,const float* rotation,
                       bool local=false,float* applied=nullptr) {
    float oldPosition[3],oldRotation[4];
    Pose(target.actor,oldPosition,oldRotation);
    if(!target.placement) {
        if(!SetPoseAndReset(target.actor,position?position:oldPosition,rotation?rotation:oldRotation,
            oldPosition,oldRotation))return false;
        if(applied)std::memcpy(applied,position?position:rotation,position?sizeof(oldPosition):sizeof(oldRotation));
        return true;
    }
    // Write only the selected channel of the game's slot. Apply the resulting
    // world channel to the controller immediately so ResetModel samples it
    // in this tick, then let the native job continue reading the locator.
    const bool moving=position!=nullptr;
    const char* setterName=moving?(local?"set_localPosition":"set_position"):(local?"set_localRotation":"set_rotation");
    const auto setter=Method(objectClass_(target.placement),setterName,1,false,{0x11});
    void* valueClass=Class("UnityEngine",moving?"Vector3":"Quaternion");
    if(!setter||!valueClass||fromType_(param_(setter,0))!=valueClass||typeCode_(result_(setter))!=1){
        notice="拍摄布局位置写入接口不匹配";return false;
    }
    float oldSlotPosition[3],oldSlotRotation[4];
    TransformPose(target.placement,oldSlotPosition,oldSlotRotation,local);
    try {
        void* args[]{const_cast<float*>(moving?position:rotation)};
        Call(setter,target.placement,args);
        float worldPosition[3],worldRotation[4];
        TransformPose(target.placement,worldPosition,worldRotation,local);
        if(moving) {
            for(int i=0;i<3;++i)
                if(!(std::fabs(worldPosition[i]-position[i])<0.01f))
                    throw std::runtime_error("拍摄布局位置回读不匹配");
        } else {
            double dot=0;
            for(int i=0;i<4;++i)dot+=worldRotation[i]*rotation[i];
            if(!(std::fabs(std::fabs(dot)-1.0)<0.001))
                throw std::runtime_error("拍摄布局朝向回读不匹配");
        }
        if(local)TransformPose(target.placement,worldPosition,worldRotation);
        if(SetPoseAndReset(target.actor,moving?worldPosition:oldPosition,moving?oldRotation:worldRotation,
            oldPosition,oldRotation)) {
            if(applied)std::memcpy(applied,moving?worldPosition:worldRotation,moving?sizeof(worldPosition):sizeof(worldRotation));
            Trace(("Pose Photography slot: slot="+std::to_string(target.slot)+" locator="+
                std::to_string(target.placementId)+" channel="+(moving?"position":"rotation")).c_str());
            return true;
        }
    } catch(const std::exception& e) {
        notice=e.what();
    }
    try {
        void* args[]{moving?oldSlotPosition:oldSlotRotation};Call(setter,target.placement,args);
    } catch(...) {
        notice+="。恢复拍摄布局位置失败";
        Trace("Pose Photography slot rollback failed");
    }
    return false;
}

const PoseBaseline& ScenePoseBaseline(const SceneActor& expected,const ScenePoseTarget& target) {
    auto it=std::find_if(poseBaselines_.begin(),poseBaselines_.end(),[&](const auto& baseline){
        return baseline.instance==expected.instance&&baseline.scene==expected.scene&&baseline.index==expected.actorIndex&&
            baseline.unique==expected.uniqueId&&baseline.placement==target.placementId;
    });
    if(it!=poseBaselines_.end())return *it;
    PoseBaseline baseline;baseline.instance=expected.instance;baseline.scene=expected.scene;
    baseline.index=expected.actorIndex;baseline.unique=expected.uniqueId;baseline.placement=target.placementId;
    if(target.placement)TransformPose(target.placement,baseline.position,baseline.rotation,true);
    else Pose(target.actor,baseline.position,baseline.rotation);
    if(expected.owned)for(const auto& lease:owned_) {
        if(lease.ready&&lease.identity.instance==expected.instance&&lease.identity.scene==expected.scene) {
            std::copy_n(lease.spawnPosition,3,baseline.position);
            break;
        }
    }
    return poseBaselines_.emplace_back(std::move(baseline));
}
bool MoveSceneActor(const SceneActor& expected,const float* position) {
    if(Faulted()||Busy()||!position){notice="人物操作繁忙或被锁定";return false;}
    for(size_t i=0;i<3;++i)if(!std::isfinite(position[i])||std::fabs(position[i])>10000){notice="位置数值无效";return false;}
    const auto target=ResolveScenePoseTarget(expected);
    if(!target.actor)return false;
    ScenePoseBaseline(expected,target);
    if(!SetScenePlacement(target,position,nullptr))return false;
    notice="人物位置已提交";return true;
}
bool ResetSceneActor(const SceneActor& expected,bool yaw,float* applied) {
    if(Faulted()||Busy()){notice="人物操作繁忙或被锁定";return false;}
    const auto target=ResolveScenePoseTarget(expected);
    if(!target.actor)return false;
    const auto& baseline=ScenePoseBaseline(expected,target);
    if(!SetScenePlacement(target,yaw?nullptr:baseline.position,yaw?baseline.rotation:nullptr,target.placement!=nullptr,applied))
        return false;
    notice=yaw?"人物朝向已重置":"人物位置已重置";return true;
}
bool TurnSceneActor(const SceneActor& expected,float degrees,bool absolute,float* requested) {
    if(Faulted()||Busy()||!std::isfinite(degrees)||std::fabs(degrees)>360){notice="人物操作繁忙或朝向数值无效";return false;}
    const auto target=ResolveScenePoseTarget(expected);
    if(!target.actor)return false;
    ScenePoseBaseline(expected,target);
    float position[3],q[4];
    if(target.placement)TransformPose(target.placement,position,q);
    else Pose(target.actor,position,q);
    if(absolute)degrees-=std::atan2(2.0f*(q[3]*q[1]+q[0]*q[2]),1.0f-2.0f*(q[1]*q[1]+q[2]*q[2]))*57.29577951308232f;
    const float half=degrees*0.008726646259971648f,c=std::cos(half),s=std::sin(half);
    const float turned[4]{c*q[0]+s*q[2],c*q[1]+s*q[3],c*q[2]-s*q[0],c*q[3]-s*q[1]};
    if(!SetScenePlacement(target,nullptr,turned))return false;
    std::copy_n(turned,4,requested);
    notice="人物朝向已提交";return true;
}
