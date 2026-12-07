#pragma once
#include "NativeApi.hpp"
#include "SceneGate.hpp"
#include <GakuActorsCameraInput.h>
#include <limits>
#include <optional>

namespace GakuActors {
// Owns one Cinemachine source and its selection on the Unity main thread.
class NativeFreeCamera {
    NativeApi* api_{};
    std::optional<NativeApi::Pin> core_, brain_, output_, source_, lens_, vcam_, transform_;
    const void *isAlive_{}, *setActive_{}, *destroy_{}, *releaseOverride_{};
    const void *activeBrain_{}, *brainOutput_{}, *mainCamera_{}, *getLiveActor_{};
    const void *setPose_{}, *setFov_{}, *setFocalLength_{}, *setNearClip_{};
    int overrideId_{-1};
    float nearClip_{}, sensorHeight_{};
    bool physical_{}, simulator_{}, mainOutput_{};
    unsigned frames_{};
    const char* selection_{};
    PerformanceMode mode_{};

    bool Alive(void* object) const {
        if (!object) return false;
        void* args[]{object};
        void* value = api_->Call(isAlive_, nullptr, args);
        return value && *static_cast<bool*>(api_->unbox_(value));
    }
    const void* Required(const char* name, const void* method, int result) const {
        if (!method || api_->typeCode_(api_->result_(method)) != result)
            throw std::runtime_error(std::string("Free camera: missing method or unexpected return type for ") + name);
        return method;
    }
    const void* Returning(const char* name, const void* method, void* klass) const {
        if (!method || !klass || api_->fromType_(api_->result_(method)) != klass)
            throw std::runtime_error(std::string("Free camera: missing method or unexpected managed type for ") + name);
        return method;
    }
    float Float(void* object, const char* name) const {
        void* value = api_->Call(Required(name, api_->On(object, name), 0x0c), object);
        if (!value) throw std::runtime_error("Free camera: missing lens value");
        return *static_cast<float*>(api_->unbox_(value));
    }
    void SetActive(bool active) {
        void* args[]{&active};
        api_->Call(setActive_, source_->Get(), args);
    }
    void* AddComponent(const void* add, void* klass) {
        NativeApi::Pin type(*api_, api_->typeObject_(api_->classType_(klass)));
        if (!type.Get()) throw std::runtime_error("Free camera: unavailable component type");
        void* args[]{type.Get()};
        void* result = api_->Call(add, source_->Get(), args);
        if (!result || api_->objectClass_(result) != klass)
            throw std::runtime_error("Free camera: component creation failed");
        return result;
    }
public:
    void Configure(NativeApi* api) { api_ = api; }
    unsigned Frames() const { return frames_; }
    const char* Selection() const { return selection_ ? selection_ : "none"; }
    bool EnvironmentReady() const { return api_ && api_->Ready(); }
    bool Valid() const {
        if (!brain_ || !output_ || !Alive(brain_->Get()) || !Alive(output_->Get()) ||
            !api_->Bool(brain_->Get(), "get_isActiveAndEnabled") ||
            api_->Call(brainOutput_,brain_->Get()) != output_->Get()) return false;
        const int count=api_->Int(core_->Get(),"get_BrainCount");
        if (count<=0 || (selection_ && overrideId_<0 && count!=1)) return false;
        if (simulator_) return api_->Call(getLiveActor_) && api_->Call(mainCamera_) == output_->Get();
        if (mode_==PerformanceMode::Live) {
            int index=0;
            void* args[]{&index};
            return api_->Call(activeBrain_,core_->Get(),args)==brain_->Get();
        }
        return true;
    }

    // Select the output before the caller acquires Authority. This only
    // inspects existing objects. Start creates and installs the source.
    void* FindOutput(PerformanceMode mode, int scene) {
        if (!EnvironmentReady() || !scene) return nullptr;
        try {
            const auto object = api_->Class("UnityEngine", "Object");
            const auto camera = api_->Class("UnityEngine", "Camera");
            const auto core = api_->Class("Cinemachine", "CinemachineCore");
            const auto brain = api_->Class("Cinemachine", "CinemachineBrain");
            if (!object || !camera || !core || !brain ||
                !api_->Class("Cinemachine", "CinemachineExternalCamera")) return nullptr;

            if (const auto host = api_->Class("TrueEnd.Host", "GakuLoaderHost")) {
                const auto actor = api_->Class("Campus.Common", "CampusActorController");
                getLiveActor_ = Returning("GakuLoaderHost.GetLiveActor",
                    api_->Method(host, "GetLiveActor", 0, true), actor);
                simulator_ = api_->Call(getLiveActor_) != nullptr;
                if (!simulator_) return nullptr;
            }
            if (!simulator_ && mode == PerformanceMode::None) return nullptr;

            const auto coreInstance = Returning("CinemachineCore.get_Instance", api_->Method(core, "get_Instance", 0, true), core);
            activeBrain_ = Returning("CinemachineCore.GetActiveBrain", api_->Method(core, "GetActiveBrain", 1, false, {8}), brain);
            brainOutput_ = Returning("CinemachineBrain.get_OutputCamera", api_->Method(brain, "get_OutputCamera", 0), camera);
            mainCamera_ = Returning("Camera.get_main", api_->Method(camera, "get_main", 0, true), camera);
            isAlive_ = Required("Object.op_Implicit", api_->Method(object, "op_Implicit", 1, true, {0x12}), 2);
            if (api_->fromType_(api_->param_(isAlive_, 0)) != object) return nullptr;

            core_.emplace(*api_, api_->Call(coreInstance));
            NativeApi::Pin main(*api_, api_->Call(mainCamera_));
            const int count = core_->Get() ? api_->Int(core_->Get(), "get_BrainCount") : 0;
            for (int i = 0; count <= 64 && i < count; ++i) {
                void* args[]{&i};
                NativeApi::Pin candidate(*api_, api_->Call(activeBrain_, core_->Get(), args));
                if (!Alive(candidate.Get()) || !api_->Bool(candidate.Get(), "get_isActiveAndEnabled")) continue;
                NativeApi::Pin candidateOutput(*api_, api_->Call(brainOutput_, candidate.Get()));
                if (!Alive(candidateOutput.Get())) continue;
                const bool isMain = candidateOutput.Get() == main.Get();
                if (simulator_) {
                    // True End's Live camera can be outside the stage scene and on any brain.
                    if (!isMain) continue;
                } else {
                    // DMM 2026-11-08 dump: CampusLiveTimelineController.UpdateCameraOverride uses brain 0.
                    if (mode == PerformanceMode::Live ? i != 0 : !isMain && count != 1) continue;
                    const int outputScene = api_->SceneOf(api_->GameObject(candidateOutput.Get()));
                    if (outputScene != scene && outputScene != api_->ActiveSceneHandle() && !isMain) continue;
                }
                brain_.emplace(*api_, candidate.Get());
                output_.emplace(*api_, candidateOutput.Get());
                if (!brain_->Get() || !output_->Get()) break;
                mainOutput_ = isMain;
                mode_ = mode;
                return output_->Get();
            }
        } catch (const std::exception& e) {
            api_->Trace(e.what());
        }
        Stop();
        return nullptr;
    }

    bool Start(GakuActorsCameraPoseV1& seed) {
        if (!brain_ || !output_) return false;
        try {
            const auto object = api_->Class("UnityEngine", "Object");
            const auto gameObject = api_->Class("UnityEngine", "GameObject");
            const auto camera = api_->Class("UnityEngine", "Camera");
            const auto transform = api_->Class("UnityEngine", "Transform");
            const auto systemType = api_->Class("System", "Type");
            const auto brain = api_->Class("Cinemachine", "CinemachineBrain");
            const auto vcam = api_->Class("Cinemachine", "CinemachineExternalCamera");
            const auto cameraInterface = api_->Class("Cinemachine", "ICinemachineCamera");
            if (!Valid() || !object || !gameObject || !camera || !transform || !systemType ||
                !brain || !vcam || !cameraInterface || !api_->assignable_(cameraInterface, vcam))
                return false;

            const auto ctor = Required("GameObject..ctor", api_->Method(gameObject, ".ctor", 1, false, {0x0e}), 1);
            const auto add = Returning("GameObject.AddComponent", api_->Method(gameObject, "AddComponent", 1, false, {0x12}),
                                       api_->Class("UnityEngine", "Component"));
            const auto copy = Required("Camera.CopyFrom", api_->Method(camera, "CopyFrom", 1, false, {0x12}), 1);
            const auto enabled = Required("Camera.set_enabled", api_->Method(camera, "set_enabled", 1, false, {2}), 1);
            const auto overrideCamera = Required("CinemachineBrain.SetCameraOverride", api_->Method(brain, "SetCameraOverride", 5, false, {8, 0x12, 0x12, 0x0c, 0x0c}), 8);
            releaseOverride_ = Required("CinemachineBrain.ReleaseCameraOverride", api_->Method(brain, "ReleaseCameraOverride", 1, false, {8}), 1);
            setActive_ = Required("GameObject.SetActive", api_->Method(gameObject, "SetActive", 1, false, {2}), 1);
            destroy_ = Required("Object.Destroy", api_->Method(object, "Destroy", 1, true, {0x12}), 1);
            setPose_ = Required("Transform.SetPositionAndRotation", api_->Method(transform, "SetPositionAndRotation", 2, false, {0x11, 0x11}), 1);
            setFov_ = Required("Camera.set_fieldOfView", api_->Method(camera, "set_fieldOfView", 1, false, {0x0c}), 1);
            setFocalLength_ = Required("Camera.set_focalLength", api_->Method(camera, "set_focalLength", 1, false, {0x0c}), 1);
            setNearClip_ = Required("Camera.set_nearClipPlane", api_->Method(camera, "set_nearClipPlane", 1, false, {0x0c}), 1);
            const auto vector3 = api_->Class("UnityEngine", "Vector3");
            const auto quaternion = api_->Class("UnityEngine", "Quaternion");
            uint32_t align{};
            if (!vector3 || !quaternion || api_->valueSize_(vector3, &align) != sizeof(seed.position) ||
                api_->valueSize_(quaternion, &align) != sizeof(seed.rotation) ||
                api_->fromType_(api_->param_(setPose_, 0)) != vector3 ||
                api_->fromType_(api_->param_(setPose_, 1)) != quaternion ||
                api_->fromType_(api_->param_(add, 0)) != systemType ||
                api_->fromType_(api_->param_(copy, 0)) != camera ||
                api_->fromType_(api_->param_(destroy_, 0)) != object ||
                api_->fromType_(api_->param_(overrideCamera, 1)) != cameraInterface ||
                api_->fromType_(api_->param_(overrideCamera, 2)) != cameraInterface) return false;

            auto* output = output_->Get();
            api_->Pose(output, seed.position, seed.rotation);
            seed.fov = Float(output, "get_fieldOfView");
            nearClip_ = Float(output, "get_nearClipPlane");
            if (!std::isfinite(seed.fov) || seed.fov < 1 || seed.fov > 179 ||
                !std::isfinite(nearClip_) || nearClip_ <= 0 || api_->Bool(output, "get_orthographic"))
                throw std::runtime_error("Free camera: unsupported output lens");
            physical_ = api_->Bool(output, "get_usePhysicalProperties");
            if (physical_) {
                const auto vector2 = api_->Class("UnityEngine", "Vector2");
                const auto getter = Returning("Camera.get_sensorSize", api_->On(output, "get_sensorSize"), vector2);
                NativeApi::Pin sensor(*api_, api_->Call(getter, output));
                if (!sensor.Get() || api_->valueSize_(vector2, &align) != 2 * sizeof(float))
                    throw std::runtime_error("Free camera: unsupported sensor size");
                sensorHeight_ = static_cast<float*>(api_->unbox_(sensor.Get()))[1];
                if (!std::isfinite(sensorHeight_) || sensorHeight_ <= 0)
                    throw std::runtime_error("Free camera: invalid physical sensor height");
            }

            NativeApi::Pin name(*api_, api_->NewManagedString("GakuActors Free Camera"));
            source_.emplace(*api_, api_->objectNew_(gameObject));
            if (!name.Get() || !source_->Get()) throw std::runtime_error("Free camera: camera object allocation failed");
            void* nameArgs[]{name.Get()};
            api_->Call(ctor, source_->Get(), nameArgs);
            SetActive(false);
            lens_.emplace(*api_, AddComponent(add, camera));
            if (!lens_->Get()) throw std::runtime_error("Free camera: camera component handle failed");
            void* copyArgs[]{output};
            api_->Call(copy, lens_->Get(), copyArgs);
            bool disabled = false;
            void* disableArgs[]{&disabled};
            api_->Call(enabled, lens_->Get(), disableArgs);
            vcam_.emplace(*api_, AddComponent(add, vcam));
            transform_.emplace(*api_, api_->Call(api_->On(source_->Get(), "get_transform"), source_->Get()));
            if (!vcam_->Get() || !transform_->Get() || !Update(seed))
                throw std::runtime_error("Free camera: initial pose rejected");

            if (!simulator_ && mode_ == PerformanceMode::Photography && mainOutput_ &&
                api_->Int(core_->Get(), "get_BrainCount") == 1) {
                // DMM 2026-11-08 dump: PhotographyActivityCameraController.set_Priority.
                // With a single brain the priority queue is scoped to this output.
                auto priority = (std::numeric_limits<int>::max)();
                auto layer = api_->Int(api_->GameObject(output), "get_layer");
                auto layerMask = static_cast<uint32_t>(api_->Int(output, "get_cullingMask"));
                if (layer < 0 || layer >= 32 || !(layerMask & (uint32_t{1} << layer))) {
                    for (layer = 0; layer < 32 && !(layerMask & (uint32_t{1} << layer)); ++layer) {}
                }
                if (layer < 32) {
                    void* layerArgs[]{&layer};
                    const auto setLayer = Required("GameObject.set_layer", api_->Method(gameObject, "set_layer", 1, false, {8}), 1);
                    api_->Call(setLayer, source_->Get(), layerArgs);
                    const auto setPriority = Required("CinemachineExternalCamera.set_Priority", api_->Method(vcam, "set_Priority", 1, false, {8}), 1);
                    void* priorityArgs[]{&priority};
                    api_->Call(setPriority, vcam_->Get(), priorityArgs);
                    SetActive(true);
                    selection_ = "photo-priority";
                    return true;
                }
            }

            // DMM 2026-11-08 dump: CampusLiveTimelineController.ApplyCameraOverride
            // and ClearCameraOverride. Keep the source inactive in the priority queue.
            int freshId = -1;
            float fullWeight = 1.0f, deltaTime = -1.0f;
            void* overrideArgs[]{&freshId, nullptr, vcam_->Get(), &fullWeight, &deltaTime};
            void* result = api_->Call(overrideCamera, brain_->Get(), overrideArgs);
            if (!result) throw std::runtime_error("Free camera: missing Cinemachine override ID");
            overrideId_ = *static_cast<int*>(api_->unbox_(result));
            if (overrideId_ < 0) throw std::runtime_error("Free camera: Cinemachine override rejected");
            selection_ = simulator_ ? "true-end-brain-override" :
                mode_ == PerformanceMode::Live ? "live-brain-override" :
                mode_ == PerformanceMode::Photography ? "photo-brain-override" : "brain-override";
            return true;
        } catch (const std::exception& e) {
            api_->Trace(e.what());
            Stop();
            return false;
        }
    }

    bool Update(const GakuActorsCameraPoseV1& pose) {
        if (!source_ || !lens_ || !transform_ || !Alive(transform_->Get()) || !Alive(lens_->Get())) return false;
        for (float value : pose.position) if (!std::isfinite(value)) return false;
        float norm = 0;
        for (float value : pose.rotation) norm += value * value;
        if (!std::isfinite(norm) || std::fabs(norm - 1.0f) > 0.01f || !std::isfinite(pose.fov)) return false;
        void* poseArgs[]{const_cast<float*>(pose.position), const_cast<float*>(pose.rotation)};
        api_->Call(setPose_, transform_->Get(), poseArgs);
        float zoom = std::clamp(pose.fov, 1.0f, 179.0f);
        if (physical_) {
            constexpr float degreesToHalfRadians = 0.00872664626f;
            zoom = sensorHeight_ / (2.0f * std::tan(zoom * degreesToHalfRadians));
        }
        void* zoomArgs[]{&zoom};
        api_->Call(physical_ ? setFocalLength_ : setFov_, lens_->Get(), zoomArgs);
        float clip = pose.firstPerson ? (std::min)(0.001f, nearClip_) : nearClip_;
        void* clipArgs[]{&clip};
        api_->Call(setNearClip_, lens_->Get(), clipArgs);
        ++frames_;
        return true;
    }

    bool Stop() {
        bool stopped = true;
        if (overrideId_ >= 0) {
            try {
                if (brain_ && Alive(brain_->Get())) {
                    void* args[]{&overrideId_};
                    api_->Call(releaseOverride_, brain_->Get(), args);
                }
                overrideId_ = -1;
            } catch (...) { stopped = false; }
        }
        if (source_) {
            try {
                if (Alive(source_->Get())) {
                    SetActive(false);
                    void* args[]{source_->Get()};
                    api_->Call(destroy_, nullptr, args);
                }
                source_.reset();
            } catch (...) { stopped = false; }
        }
        if (stopped) {
            transform_.reset();
            vcam_.reset();
            lens_.reset();
            output_.reset();
            brain_.reset();
            core_.reset();
            selection_ = nullptr;
            simulator_ = false;
            frames_ = 0;
        }
        return stopped;
    }
};
}
