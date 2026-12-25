#pragma once
#include "NativeApi.hpp"
#include <GakuCamera.h>
#include <GakuCameraAuthority.h>
#include <GakuPlugin.h>
#include <atomic>
#include <memory>
#include <string>

namespace GakuActors {
// Coordinates the button and scene lifetime with the hosted camera service
// (either GakuLoader Camera Authority or legacy Localify camera hooks).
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
    LocalifyFreeCameraControl service_{};
    CameraCorePoseControl poseSvc_{};
    GakuCameraServiceV1 camSvc_{};
    GakuCameraAuthorityServiceV1 authSvc_{};
    struct ProviderControl { std::atomic<FreeCamera*> owner{nullptr}; };
    std::shared_ptr<ProviderControl> providerCtrl_;
    bool providerRegistered_{false};
    void* targetCamera_{nullptr};
    bool usingAuthority_{false};
    bool pendingAuthority_{false};
    uint64_t leaseId_{0};
    uint64_t leaseEpoch_{0};
    std::atomic_bool active_{false};
    uint64_t startPushes_{};
    LocalifyFreeCameraControl Provider(const GakuHostApi& host)const{
        LocalifyFreeCameraControl service{};
        if(!host.queryService)return {};
        // Loader owns Cinemachine and transform writes. In that mode the input
        // controller must live in the same DLL as the pose sampler, even if
        // legacy Localify advertises a control service during startup.
        const bool integrated=AuthorityReady();
        auto result=host.queryService(host.hostContext,integrated?"gakuactors.camera-core":"gakulocalify.free-camera-control",1,sizeof(service),&service);
        if(!integrated&&result!=GAKU_OK){
            service={};
            result=host.queryService(host.hostContext,"gakuactors.camera-core",1,sizeof(service),&service);
        }
        if(result!=GAKU_OK||service.abiVersion!=1||service.structSize<sizeof(service)||!service.setEnabled||
           !service.isEnabled||!service.protectionReady||!service.stats)return {};
        return service;
    }

    bool QueryControl(const GakuHostApi& host){
        const auto service=Provider(host);
        if(!service.setEnabled){
            return false;
        }
        service_=service;
        CameraCorePoseControl pose{};
        if(host.queryService(host.hostContext,"gakuactors.camera-core-pose",1,sizeof(pose),&pose)==GAKU_OK&&
            pose.abiVersion==1&&pose.structSize>=sizeof(pose)&&pose.sampleDesiredState&&pose.seedFromCameraState){
            poseSvc_=pose;
        } else {
            poseSvc_={};
        }
        return true;
    }
    bool SubmitAuthorityFrame(){
        if(!usingAuthority_||leaseId_==0||!authSvc_.submitState||!poseSvc_.sampleDesiredState)return false;
        float pos[3]{},rot[4]{},fov=60.0f;uint32_t mode=0;
        if(!poseSvc_.sampleDesiredState(pos,rot,&fov,&mode))return false;
        if(auditView){
            std::copy_n(auditPose.data(),3,pos);
            std::copy_n(auditPose.data()+3,4,rot);
            fov=auditPose[7];mode=1;
            // Keep the camera provider's own late pose in sync with the lease.
            if(poseSvc_.seedFromCameraState)poseSvc_.seedFromCameraState(pos,rot,fov);
        }
        GakuCameraDesiredStateV1 desired{};
        desired.abiVersion=GAKU_CAMERA_AUTHORITY_VERSION;
        desired.structSize=sizeof(desired);
        desired.resourceMask=GAKU_CAMERA_RES_POSE|GAKU_CAMERA_RES_LENS;
        desired.suppressMask=GAKU_CAMERA_RES_FOCUS|GAKU_CAMERA_RES_CINEMACHINE;
        desired.position[0]=pos[0];desired.position[1]=pos[1];desired.position[2]=pos[2];
        desired.rotation[0]=rot[0];desired.rotation[1]=rot[1];desired.rotation[2]=rot[2];desired.rotation[3]=rot[3];
        desired.fov=fov;
        if(mode==1u){
            desired.stateFlags=GAKU_CAMERA_STATE_HAS_CLIP;
            desired.nearClipPlane=0.001f;
            desired.farClipPlane=1000.0f;
        }
        return authSvc_.submitState(authSvc_.context,leaseId_,&desired)==GAKU_OK;
    }
    static void OnAuthorityReleaseRequested(void* userData,uint64_t leaseId,uint32_t){
        if(!userData)return;
        if(auto* self=static_cast<ProviderControl*>(userData)->owner.load(std::memory_order_acquire)){
            self->HandleAuthorityReleaseRequested(leaseId);
        }
    }
    static void OnAuthorityAvailable(void* userData,uint64_t){
        if(!userData)return;
    }
    void HandleAuthorityReleaseRequested(uint64_t leaseId){
        if(leaseId==0||leaseId_!=leaseId)return;
        const bool ok=!service_.setEnabled||service_.setEnabled(0)==GAKU_OK;
        active_.store(false,std::memory_order_release);
        usingAuthority_=false;pendingAuthority_=false;leaseId_=0;leaseEpoch_=0;targetCamera_=nullptr;
        service_={};
        status=ok?"自由视角已让出相机控制权":"自由视角释放相机失败";
        if(authSvc_.confirmRelease){
            authSvc_.confirmRelease(authSvc_.context,leaseId,ok?GAKU_OK:GAKU_E_INTERNAL);
        }
    }
    bool FinishAuthorityEnable(){
        GakuCameraStateV1 liveSeed{};
        liveSeed.abiVersion=GAKU_CAMERA_VERSION;liveSeed.structSize=sizeof(liveSeed);
        void* cam=targetCamera_;
        if((!cam||(camSvc_.isCameraAlive&&camSvc_.isCameraAlive(camSvc_.context,cam)==0))&&camSvc_.getMainCamera){
            void* mainCam=nullptr;
            if(camSvc_.getMainCamera(camSvc_.context,&mainCam)==GAKU_OK&&mainCam)cam=mainCam;
        }
        const bool hasLiveSeed=cam&&camSvc_.readState&&
            camSvc_.readState(camSvc_.context,cam,sizeof(liveSeed),&liveSeed)==GAKU_OK;
        if(!service_.setEnabled||service_.setEnabled(1)!=GAKU_OK){
            if(leaseId_!=0&&authSvc_.releaseLease){
                authSvc_.releaseLease(authSvc_.context,leaseId_,GAKU_CAMERA_RELEASE_RESTORE_NATIVE);
            }
            leaseId_=0;leaseEpoch_=0;targetCamera_=nullptr;usingAuthority_=false;pendingAuthority_=false;
            status="自由视角不可用：相机组件未准备就绪，请检查日志";return false;
        }
        if(hasLiveSeed&&poseSvc_.seedFromCameraState){
            poseSvc_.seedFromCameraState(liveSeed.position,liveSeed.rotation,liveSeed.fov);
        }
        usingAuthority_=true;pendingAuthority_=false;
        if(!SubmitAuthorityFrame()){
            DisableInternal(true);
            status="自由视角首帧提交失败，已交还相机";
            return false;
        }
        uint64_t keys{},queries{};service_.stats(&keys,&queries,&startPushes_);
        active_.store(true,std::memory_order_release);
        status="已启用自由视角：WASD 移动，方向键转向，空格 / Ctrl 升降，Q / E 视野，F 切换模式";
        return true;
    }
    void DisableInternal(bool releaseLease){
        active_.store(false,std::memory_order_release);
        const bool wasAuth=usingAuthority_||pendingAuthority_;
        const uint64_t lease=leaseId_;
        usingAuthority_=false;pendingAuthority_=false;leaseId_=0;leaseEpoch_=0;targetCamera_=nullptr;
        if(service_.setEnabled)service_.setEnabled(0);
        if(releaseLease&&wasAuth&&lease!=0&&authSvc_.releaseLease){
            authSvc_.releaseLease(authSvc_.context,lease,GAKU_CAMERA_RELEASE_RESTORE_NATIVE);
        }
        service_={};
        status="自由视角已关闭";
    }
public:
    // Diagnostic pose is only consumed under our existing camera lease.
    std::array<float,8> auditPose{};
    bool auditView=false;
    ~FreeCamera(){Shutdown();}
    void Shutdown(){
        DisableInternal(true);
        if(providerCtrl_)providerCtrl_->owner.store(nullptr,std::memory_order_release);
        if(providerRegistered_&&authSvc_.unregisterProvider){
            authSvc_.unregisterProvider(authSvc_.context);
            providerRegistered_=false;
        }
    }
    std::string status{"自由视角未启用"};
    void Configure(NativeApi*,const GakuHookService&,const GakuMainThreadService& main){main_=main;}
    bool Active()const{return active_.load(std::memory_order_acquire);}
    bool IsAuthorityPending()const{return pendingAuthority_;}
    bool UsingAuthority()const{return usingAuthority_;}
    uint64_t LeaseId()const{return leaseId_;}
    uint64_t LeaseEpoch()const{return leaseEpoch_;}
    bool FrameReady()const{return Active()&&service_.isEnabled&&service_.isEnabled()&&service_.protectionReady&&service_.protectionReady();}
    void SetTextInput(bool){}
    void PrewarmAuthority(const GakuHostApi& host){
        if(!host.queryService)return;
        GakuCameraServiceV1 cam{};GakuCameraAuthorityServiceV1 auth{};
        if(host.queryService(host.hostContext,GAKU_SERVICE_CAMERA,GAKU_CAMERA_VERSION,sizeof(cam),&cam)==GAKU_OK&&
            cam.abiVersion==GAKU_CAMERA_VERSION&&cam.structSize>=sizeof(cam))camSvc_=cam;
        if(host.queryService(host.hostContext,GAKU_SERVICE_CAMERA_AUTHORITY,GAKU_CAMERA_AUTHORITY_VERSION,sizeof(auth),&auth)==GAKU_OK&&
            auth.abiVersion==GAKU_CAMERA_AUTHORITY_VERSION&&auth.structSize>=sizeof(auth))authSvc_=auth;
        if(authSvc_.registerProvider&&!providerRegistered_){
            if(!providerCtrl_)providerCtrl_=std::make_shared<ProviderControl>();
            providerCtrl_->owner.store(this,std::memory_order_release);
            GakuCameraProviderCallbacksV1 callbacks{};
            callbacks.abiVersion=GAKU_CAMERA_AUTHORITY_VERSION;
            callbacks.structSize=sizeof(callbacks);
            callbacks.providerId="gakuactors";
            callbacks.userData=providerCtrl_.get();
            callbacks.onReleaseRequested=&FreeCamera::OnAuthorityReleaseRequested;
            callbacks.onAuthorityAvailable=&FreeCamera::OnAuthorityAvailable;
            if(authSvc_.registerProvider(authSvc_.context,&callbacks)==GAKU_OK){
                providerRegistered_=true;
            }
        }
    }
    bool HasAuthority(const GakuHostApi& host){
        PrewarmAuthority(host);
        return AuthorityReady();
    }
    bool AuthorityReady()const{
        return camSvc_.isReady&&camSvc_.isReady(camSvc_.context)!=0&&
            camSvc_.getMainCamera&&camSvc_.readState&&
            authSvc_.acquireLease&&authSvc_.releaseLease&&authSvc_.submitState&&authSvc_.getLeaseState;
    }
    bool BeginAuthorityEnable(const GakuHostApi& host,bool& outPending){
        outPending=false;
        if(Active())return true;
        if(!main_.isMainThread||!main_.isMainThread(main_.context)||!host.queryService){status="自由视角不可用：主线程服务缺失";return false;}
        if(!HasAuthority(host)){status="自由视角不可用：Camera Authority 服务未就绪";return false;}
        if(!QueryControl(host)||!poseSvc_.sampleDesiredState){status="自由视角不可用：相机组件未加载或缺少姿态接口";return false;}
        void* mainCam=nullptr;
        if(camSvc_.getMainCamera(camSvc_.context,&mainCam)!=GAKU_OK||!mainCam){status="自由视角不可用：未找到主相机";return false;}
        targetCamera_=mainCam;
        uint64_t leaseId=0,epoch=0;uint32_t leaseState=GAKU_CAMERA_LEASE_NONE;
        const auto st=authSvc_.acquireLease(authSvc_.context,mainCam,
            GAKU_CAMERA_RES_POSE|GAKU_CAMERA_RES_LENS|GAKU_CAMERA_RES_FOCUS|GAKU_CAMERA_RES_CINEMACHINE,
            GAKU_CAMERA_ACQUIRE_REQUEST_HANDOFF,&leaseId,&leaseState,&epoch);
        if(st!=GAKU_OK||leaseId==0){
            targetCamera_=nullptr;
            status="自由视角不可用：无法获取 Camera Authority 租约 ("+std::to_string(st)+")";
            return false;
        }
        leaseId_=leaseId;leaseEpoch_=epoch;
        if(leaseState==GAKU_CAMERA_LEASE_ACTIVE){
            return FinishAuthorityEnable();
        }
        if(leaseState==GAKU_CAMERA_LEASE_PENDING){
            pendingAuthority_=true;outPending=true;
            status="正在等待 Camera Authority 移交控制权";
            return true;
        }
        authSvc_.releaseLease(authSvc_.context,leaseId_,GAKU_CAMERA_RELEASE_RESTORE_NATIVE);
        leaseId_=0;leaseEpoch_=0;targetCamera_=nullptr;
        status="自由视角不可用：Camera Authority 返回异常状态";
        return false;
    }
    int PollAuthorityEnable(){
        if(!pendingAuthority_||leaseId_==0||!authSvc_.getLeaseState)return -1;
        uint32_t state=GAKU_CAMERA_LEASE_NONE;uint64_t epoch=0;
        const auto st=authSvc_.getLeaseState(authSvc_.context,leaseId_,&state,&epoch);
        if(st!=GAKU_OK)return -1;
        if(state==GAKU_CAMERA_LEASE_PENDING)return 0;
        if(state==GAKU_CAMERA_LEASE_ACTIVE){
            leaseEpoch_=epoch;
            return FinishAuthorityEnable()?1:-1;
        }
        return -1;
    }
    void TickAuthority(){
        if(!Active()||!usingAuthority_||leaseId_==0||!authSvc_.getLeaseState)return;
        uint32_t state=GAKU_CAMERA_LEASE_NONE;uint64_t epoch=0;
        if(authSvc_.getLeaseState(authSvc_.context,leaseId_,&state,&epoch)!=GAKU_OK||state!=GAKU_CAMERA_LEASE_ACTIVE){
            DisableInternal(false);
            status="自由视角租约已被回收";
            return;
        }
        leaseEpoch_=epoch;
        if(!SubmitAuthorityFrame()){
            DisableInternal(true);
            status="自由视角更新失败，已交还相机";
        }
    }
    bool Enable(const GakuHostApi& host){
        if(Active())return true;
        if(!main_.isMainThread||!main_.isMainThread(main_.context)||!host.queryService){status="自由视角不可用：主线程服务缺失";return false;}
        if(!QueryControl(host)){status="自由视角不可用：相机组件未加载";return false;}
        if(service_.setEnabled(1)!=GAKU_OK){status="自由视角不可用：相机组件未准备就绪，请检查日志";return false;}
        usingAuthority_=false;pendingAuthority_=false;
        uint64_t keys{},queries{};service_.stats(&keys,&queries,&startPushes_);active_.store(true,std::memory_order_release);
        status="已启用自由视角：WASD 移动，方向键转向，空格 / Ctrl 升降，Q / E 视野，F 切换模式";return true;
    }
    bool Available(const GakuHostApi& host)const{return Provider(host).setEnabled!=nullptr;}
    bool ProviderActive(const GakuHostApi& host)const{
        // Stage may be using our keyboard and pose services under its own lease.
        // The shared input switch is not evidence that Actors owns the camera.
        if(AuthorityReady())return usingAuthority_ && Active() && service_.isEnabled && service_.isEnabled();
        const auto service=Provider(host);
        return service.isEnabled&&service.isEnabled();
    }
    bool DisableFromUser(const GakuHostApi& host){
        if(Active()||pendingAuthority_||usingAuthority_)return Disable();
        if(AuthorityReady())return true;
        const auto service=Provider(host);
        const bool ok=!service.isEnabled||!service.isEnabled()||
            (main_.isMainThread&&main_.isMainThread(main_.context)&&service.setEnabled(0)==GAKU_OK);
        status=ok?"自由视角已关闭":"自由视角未能关闭，请检查日志";
        return ok;
    }
    bool Disable(){
        DisableInternal(true);
        return true;
    }
    void Scene(bool allowed){
        if(!allowed&&(Active()||pendingAuthority_)){Disable();return;}
        if(Active()&&service_.isEnabled&&!service_.isEnabled()){
            DisableInternal(true);
            status="相机组件已停止自由视角，请检查快捷键屏蔽日志";
        }
    }
    std::string Diagnostics()const{
        uint64_t keys{},queries{},pushes{};if(service_.stats)service_.stats(&keys,&queries,&pushes);
        return "Free camera: authority="+std::to_string(usingAuthority_?1:0)+
            " lease="+std::to_string(leaseId_)+" epoch="+std::to_string(leaseEpoch_)+
            " shortcut_block="+std::to_string(FrameReady()?1:0)+
            " forwarded_window_keys="+std::to_string(keys)+" blocked_unity_queries="+std::to_string(queries)+
            " camera_pushes="+std::to_string(pushes>=startPushes_?pushes-startPushes_:0);
    }
};
}
