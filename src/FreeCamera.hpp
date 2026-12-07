#pragma once
#include "NativeFreeCamera.hpp"
#include <GakuCameraAuthority.h>
#include <atomic>
#include <string>

namespace GakuActors {
struct LocalifyFreeCameraControl {
    uint32_t abiVersion,structSize;
    GakuStatus(*setEnabled)(uint32_t);
    uint32_t(*isEnabled)();
    uint32_t(*protectionReady)();
    void(*stats)(uint64_t*,uint64_t*,uint64_t*);
};
struct CameraCorePoseControl {
    uint32_t abiVersion,structSize;
    uint32_t(*sampleDesiredState)(float outPos[3],float outRot[4],float* outFov,uint32_t* outMode);
    void(*seedFromCameraState)(const float pos[3],const float rot[4],float fov);
};

class FreeCamera {
    GakuMainThreadService main_{};
    GakuLogService log_{};
    LocalifyFreeCameraControl service_{};
    GakuActorsCameraInputV1 input_{};
    CameraCorePoseControl poseSvc_{};
    NativeFreeCamera native_;
    GakuCameraServiceV1 camSvc_{};
    GakuCameraAuthorityServiceV1 authSvc_{};
    GakuStatus authorityLookup_{GAKU_E_UNAVAILABLE};
    bool providerRegistered_{};
    uint64_t leaseId_{}, leaseEpoch_{};
    std::atomic_bool active_{false};
    uint64_t startPushes_{};

    template<class Service>
    static GakuStatus Query(const GakuHostApi& host,const char* name,Service& service) {
        if(!host.queryService)return GAKU_E_UNAVAILABLE;
        const auto result=host.queryService(host.hostContext,name,1,sizeof(service),&service);
        if(result!=GAKU_OK)return result;
        if(service.abiVersion!=1)return GAKU_E_VERSION;
        return service.structSize>=sizeof(service)?GAKU_OK:GAKU_E_SIZE;
    }
    static LocalifyFreeCameraControl Provider(const GakuHostApi& host,bool integratedOnly=false,
        GakuStatus* lookupStatus=nullptr) {
        LocalifyFreeCameraControl service{};
        auto result=integratedOnly?GAKU_E_UNAVAILABLE:Query(host,"gakulocalify.free-camera-control",service);
        if(result!=GAKU_OK){
            service={};
            result=Query(host,"gakuactors.camera-core",service);
        }
        if(result==GAKU_OK&&(!service.setEnabled||!service.isEnabled||!service.protectionReady||!service.stats))
            result=GAKU_E_UNAVAILABLE;
        if(lookupStatus)*lookupStatus=result;
        return result==GAKU_OK?service:LocalifyFreeCameraControl{};
    }
    static GakuActorsCameraInputV1 Input(const GakuHostApi& host) {
        GakuActorsCameraInputV1 input{};
        if(Query(host,GAKU_SERVICE_ACTORS_CAMERA_INPUT,input)!=GAKU_OK||
           !input.setSeed||!input.sample||!input.isReady||!input.isReady())return {};
        return input;
    }
    void Warn(const std::string& message) const {
        if(log_.write)log_.write(log_.context,GAKU_LOG_WARNING,("[GakuActors] Free camera: "+message).c_str());
    }
    bool StartFailed(const char* call,GakuStatus result,const char* reason) {
        Warn(std::string(call)+" failed (status="+std::to_string(result)+")");
        status=reason;
        return false;
    }
    bool EnableNativeInput(const GakuHostApi& host,const GakuActorsCameraInputV1& input,
                           const GakuActorsCameraPoseV1& seed) {
        GakuStatus lookupStatus{};
        const auto service=Provider(host,true,&lookupStatus);
        if(!service.setEnabled)
            return StartFailed("queryService(gakuactors.camera-core)",lookupStatus,"自由视角不可用：相机输入组件未准备就绪");
        input_=input;
        service_=service;
        const auto result=input.setSeed(&seed);
        if(result!=GAKU_OK)
            return StartFailed("gakuactors.camera-input.setSeed",result,"自由视角不可用：相机输入组件未准备就绪");
        return true;
    }
    bool SubmitAuthorityFrame() {
        GakuCameraDesiredStateV1 desired{};
        desired.abiVersion=GAKU_CAMERA_AUTHORITY_VERSION;
        desired.structSize=sizeof(desired);
        uint32_t mode=0;
        if(!poseSvc_.sampleDesiredState(desired.position,desired.rotation,&desired.fov,&mode))return false;
        desired.resourceMask=GAKU_CAMERA_RES_POSE|GAKU_CAMERA_RES_LENS;
        desired.suppressMask=GAKU_CAMERA_RES_FOCUS|GAKU_CAMERA_RES_CINEMACHINE;
        if(mode==1u) {
            desired.stateFlags=GAKU_CAMERA_STATE_HAS_CLIP;
            desired.nearClipPlane=0.001f;
            desired.farClipPlane=1000.0f;
        }
        return authSvc_.submitState(authSvc_.context,leaseId_,&desired)==GAKU_OK;
    }
    bool EnableBroker(const GakuHostApi& host,void* output) {
        const auto service=Provider(host,true);
        CameraCorePoseControl pose{};
        if(!service.setEnabled||Query(host,"gakuactors.camera-core-pose",pose)!=GAKU_OK||
           !pose.seedFromCameraState||!pose.sampleDesiredState)
            return StartFailed("queryService(gakuactors.camera-core-pose)",GAKU_E_UNAVAILABLE,"自由视角不可用：相机姿态组件未加载");
        GakuCameraStateV1 seed{};
        seed.abiVersion=GAKU_CAMERA_VERSION;
        seed.structSize=sizeof(seed);
        const auto read=camSvc_.readState(camSvc_.context,output,sizeof(seed),&seed);
        if(read!=GAKU_OK)return StartFailed("gakuloader.camera.readState",read,"自由视角不可用：无法读取相机姿态");
        service_=service;
        const auto result=service.setEnabled(1);
        if(result!=GAKU_OK)
            return StartFailed("gakuactors.camera-core.setEnabled",result,"自由视角不可用：相机组件未准备就绪");
        poseSvc_=pose;
        poseSvc_.seedFromCameraState(seed.position,seed.rotation,seed.fov);
        if(!SubmitAuthorityFrame())
            return StartFailed("Camera Authority initial pose",GAKU_E_UNAVAILABLE,"自由视角不可用：无法应用相机姿态");
        return true;
    }
    bool StopSource() {
        active_.store(false,std::memory_order_release);
        const bool inputStopped=input_.setSeed?input_.setSeed(nullptr)==GAKU_OK:
            !service_.setEnabled||service_.setEnabled(0)==GAKU_OK;
        if(inputStopped){input_={};service_={};poseSvc_={};}
        return native_.Stop()&&inputStopped;
    }
    bool StopAndRelease() {
        if(!StopSource())return false;
        if(leaseId_) {
            const auto result=authSvc_.releaseLease(authSvc_.context,leaseId_,GAKU_CAMERA_RELEASE_RESTORE_NATIVE);
            if(result!=GAKU_OK&&result!=GAKU_E_CAMERA_STALE_LEASE&&result!=GAKU_E_SHUTTING_DOWN) {
                Warn("Camera Authority releaseLease failed (status="+std::to_string(result)+")");
                return false;
            }
        }
        leaseId_=0;leaseEpoch_=0;
        return true;
    }
    static void GAKU_CALL OnReleaseRequested(void* data,uint64_t lease,uint32_t) noexcept {
        auto& self=*static_cast<FreeCamera*>(data);
        if(lease!=self.leaseId_)return;
        // Match the default acquire policy in both directions.
        self.authSvc_.confirmRelease(self.authSvc_.context,lease,GAKU_E_CONFLICT);
    }
    bool RegisterProvider() {
        if(providerRegistered_)return true;
        const GakuCameraProviderCallbacksV1 callbacks{GAKU_CAMERA_AUTHORITY_VERSION,sizeof(callbacks),
            "gakuactors",this,OnReleaseRequested,nullptr,nullptr};
        const auto result=authSvc_.registerProvider(authSvc_.context,&callbacks);
        if(result!=GAKU_OK)
            return StartFailed("Camera Authority registerProvider",result,"自由视角不可用：相机控制权服务未就绪");
        providerRegistered_=true;
        return true;
    }
    bool EnableAuthority(const GakuHostApi& host,const GakuActorsCameraInputV1& input,void* nativeOutput) {
        if(!authSvc_.acquireLease)
            return StartFailed("queryService(gakuloader.camera-authority)",authorityLookup_,"自由视角不可用：Camera Authority 服务未就绪");

        void* output=nativeOutput;
        uint32_t mask=GAKU_CAMERA_RES_POSE|GAKU_CAMERA_RES_LENS;
        if(!output) {
            if(!camSvc_.isReady||!camSvc_.isReady(camSvc_.context)||!camSvc_.getMainCamera||
               !camSvc_.readState||!authSvc_.submitState)
                return StartFailed("gakuloader.camera readiness",GAKU_E_UNAVAILABLE,"自由视角不可用：相机服务未就绪");
            const auto result=camSvc_.getMainCamera(camSvc_.context,&output);
            if(result!=GAKU_OK||!output)
                return StartFailed("gakuloader.camera.getMainCamera",result==GAKU_OK?GAKU_E_UNAVAILABLE:result,
                    "自由视角不可用：未找到主相机");
            mask|=GAKU_CAMERA_RES_FOCUS|GAKU_CAMERA_RES_CINEMACHINE;
        }
        if(!RegisterProvider())return false;

        uint32_t state=GAKU_CAMERA_LEASE_NONE;
        const auto result=authSvc_.acquireLease(authSvc_.context,output,mask,GAKU_CAMERA_ACQUIRE_DEFAULT,
            &leaseId_,&state,&leaseEpoch_);
        if(result!=GAKU_OK||!leaseId_||state!=GAKU_CAMERA_LEASE_ACTIVE) {
            const auto error=result==GAKU_OK?GAKU_E_UNAVAILABLE:result;
            const auto reason="自由视角不可用：无法获取 Camera Authority 租约 ("+std::to_string(error)+")";
            return StartFailed("Camera Authority acquireLease",error,reason.c_str());
        }
        // With a native source, the lease reserves the output and Cinemachine
        // applies the shot. The broker receives no pose or suppression state.
        if(!nativeOutput)return EnableBroker(host,output);
        GakuActorsCameraPoseV1 seed{};
        if(!native_.Start(seed))
            return StartFailed("NativeFreeCamera::Start",GAKU_E_UNAVAILABLE,"自由视角不可用：原生相机尚未就绪");
        return EnableNativeInput(host,input,seed);
    }
public:
    ~FreeCamera(){Shutdown();}
    std::string status{"自由视角未启用"};
    void Configure(NativeApi* api,const GakuLogService& log,const GakuMainThreadService& main) {
        main_=main;log_=log;native_.Configure(api);
    }
    void PrewarmAuthority(const GakuHostApi& host) {
        GakuCameraAuthorityServiceV1 auth{};
        authorityLookup_=Query(host,GAKU_SERVICE_CAMERA_AUTHORITY,auth);
        if(authorityLookup_!=GAKU_OK)return;
        if(!auth.registerProvider||!auth.unregisterProvider||!auth.acquireLease||!auth.getLeaseState||
           !auth.confirmRelease||!auth.releaseLease) {
            authorityLookup_=GAKU_E_INVALID_ARGUMENT;
            return;
        }
        authSvc_=auth;
        GakuCameraServiceV1 camera{};
        if(Query(host,GAKU_SERVICE_CAMERA,camera)==GAKU_OK)camSvc_=camera;
    }
    bool HasAuthority() const {return authorityLookup_!=GAKU_E_UNAVAILABLE;}
    bool Active() const {return active_.load(std::memory_order_acquire);}
    bool FrameReady() const {
        return Active()&&service_.isEnabled()&&service_.protectionReady();
    }
    void SetTextInput(bool){}
    bool Enable(const GakuHostApi& host,PerformanceMode mode,int scene) {
        if(Active())return true;
        if(!main_.isMainThread||!main_.isMainThread(main_.context)||!host.queryService) {
            status="自由视角不可用：主线程服务缺失";return false;
        }
        if(!StopAndRelease()) {
            status="自由视角未能关闭，请检查日志";return false;
        }

        const auto input=Input(host);
        void* nativeOutput=input.setSeed?native_.FindOutput(mode,scene):nullptr;
        bool started=false;
        if(HasAuthority()) {
            started=EnableAuthority(host,input,nativeOutput);
        } else {
            GakuActorsCameraPoseV1 seed{};
            if(nativeOutput&&native_.Start(seed)) {
                started=EnableNativeInput(host,input,seed);
            } else if(native_.Stop()) {
                GakuStatus lookupStatus{};
                const auto service=Provider(host,false,&lookupStatus);
                if(service.setEnabled)lookupStatus=service.setEnabled(1);
                if(lookupStatus==GAKU_OK) {
                    service_=service;
                    started=true;
                } else StartFailed("legacy camera control",lookupStatus,"自由视角不可用：相机组件未准备就绪");
            }
        }
        if(!started) {
            if(!StopAndRelease())Warn("camera cleanup after failed enable is still pending");
            return false;
        }
        uint64_t keys{},queries{};
        service_.stats(&keys,&queries,&startPushes_);
        active_.store(true,std::memory_order_release);
        status="已启用自由视角：WASD 移动，方向键转向，空格 / Ctrl 升降，Q / E 视野，F 切换模式";
        return true;
    }
    bool Available(const GakuHostApi& host) const {return Provider(host,HasAuthority()).setEnabled!=nullptr;}
    bool ProviderActive(const GakuHostApi& host) const {
        if(Active())return true;
        if(HasAuthority())return false;
        const auto service=Provider(host);
        return service.isEnabled&&service.isEnabled();
    }
    bool DisableFromUser(const GakuHostApi& host) {
        if(Active()||leaseId_||service_.setEnabled||HasAuthority())return Disable();
        const auto service=Provider(host);
        const bool ok=!service.isEnabled||!service.isEnabled()||
            (main_.isMainThread&&main_.isMainThread(main_.context)&&service.setEnabled(0)==GAKU_OK);
        status=ok?"自由视角已关闭":"自由视角未能关闭，请检查日志";
        return ok;
    }
    bool Disable() {
        const bool ok=StopAndRelease();
        status=ok?"自由视角已关闭":"自由视角未能关闭，请检查日志";
        return ok;
    }
    void Shutdown() {
        StopAndRelease();
        if(providerRegistered_) {
            authSvc_.unregisterProvider(authSvc_.context);
            providerRegistered_=false;
        }
    }
    void Scene(bool allowed) {
        if(!Active()) {
            StopAndRelease();
            return;
        }
        if(!allowed){Disable();return;}
        if(leaseId_) {
            uint32_t state=GAKU_CAMERA_LEASE_NONE;
            const auto result=authSvc_.getLeaseState(authSvc_.context,leaseId_,&state,&leaseEpoch_);
            if(result!=GAKU_OK||state!=GAKU_CAMERA_LEASE_ACTIVE) {
                if(result==GAKU_OK&&state==GAKU_CAMERA_LEASE_REVOKED)leaseId_=0;
                Disable();
                status="自由视角相机控制权已释放";
                Warn("Camera Authority lease lost (status="+std::to_string(result)+", state="+std::to_string(state)+")");
                return;
            }
        }
        if(!service_.isEnabled()||!service_.protectionReady()) {
            Disable();status="相机组件已停止自由视角，请检查快捷键屏蔽日志";
            return;
        }
        if(input_.sample) {
            try {
                GakuActorsCameraPoseV1 pose{};
                if(native_.Valid()&&(!input_.sample(&pose)||native_.Update(pose)))return;
            }catch(const std::exception&){}
            Disable();status="自由视角已关闭：原生相机已变更";
        } else if(poseSvc_.sampleDesiredState) {
            SubmitAuthorityFrame();
        }
    }
    std::string Diagnostics() const {
        uint64_t keys{},queries{},pushes{};
        if(service_.stats)service_.stats(&keys,&queries,&pushes);
        const char* selection=input_.sample?native_.Selection():poseSvc_.sampleDesiredState?"authority-broker":"legacy";
        return std::string("Free camera: selection=")+selection+
            " lease="+std::to_string(leaseId_)+" epoch="+std::to_string(leaseEpoch_)+
            " native_frames="+std::to_string(native_.Frames())+" shortcut_block="+std::to_string(FrameReady()?1:0)+
            " forwarded_window_keys="+std::to_string(keys)+" blocked_unity_queries="+std::to_string(queries)+
            " camera_pushes="+std::to_string(pushes>=startPushes_?pushes-startPushes_:0);
    }
};
}
