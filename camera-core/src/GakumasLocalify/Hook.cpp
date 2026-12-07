#include "Hook.h"
#include "HookTexture.h"
#include "Plugin.h"
#include "Log.h"
#include "../deps/UnityResolve/UnityResolve.hpp"
#include "Il2cppUtils.hpp"
#include "Local.h"
#include "MasterLocal.h"
#include "HomeVoiceSubtitle.hpp"
#include "data/LocalifyData.hpp"
#include "PurchaseGuard.h"
#include <unordered_set>
#include <unordered_map>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <climits>
#include <ctime>
#include <cstring>
#include "camera/camera.hpp"
#include "config/Config.hpp"
// #include <jni.h>
#include <thread>
#include <map>
#include <set>
#include <list>
#include <vector>
#include <string_view>
#include <utility>
#include <cctype>
#include "../platformDefine.hpp"

#ifdef GKMS_WINDOWS
    #include "../windowsPlatform.hpp"
    #include "GyroEmu.hpp"
    #include "../resourceUpdate/resourceUpdate.hpp"
#endif
#ifdef GKMS_HOSTED
    #include "../host/HostedBridge.hpp"
#endif


std::unordered_set<void*> hookedStubs{};
extern std::filesystem::path gakumasLocalPath;

#define DEFINE_HOOK(returnType, name, params)                                                      \
	using name##_Type = returnType(*) params;                                                      \
	name##_Type name##_Addr = nullptr;                                                             \
	name##_Type name##_Orig = nullptr;                                                             \
	returnType name##_Hook params

/*
void UnHookAll() {
    for (const auto i: hookedStubs) {
        int result = shadowhook_unhook(i);
        if(result != 0)
        {
            int error_num = shadowhook_get_errno();
            const char *error_msg = shadowhook_to_errmsg(error_num);
            GakumasLocal::Log::ErrorFmt("unhook failed: %d - %s", error_num, error_msg);
        }
    }
}*/

namespace GakumasLocal::HookMain {
    using Il2cppString = UnityResolve::UnityType::String;
    using Il2CppGCHandle = void*;

    namespace {
        // Acceptance evidence for the text detours. Counters are relaxed: the
        // number is a trend line, not a synchronisation point.
        std::atomic<unsigned long long> g_textDetoursSeen{0};
        std::atomic<unsigned long long> g_textDetoursTranslated{0};
        std::atomic<unsigned long long> g_i18nDetoursSeen{0};
        std::atomic<unsigned long long> g_i18nDetoursTranslated{0};
        std::atomic<unsigned long long> g_freeCameraPushes{0};
#ifdef GKMS_CAMERA_ONLY
        std::atomic_bool g_cameraInputOnly{false};
#endif
        UnityResolve::UnityType::Vector3 g_freeCameraUp{0, 1, 0};
    }
    unsigned long long FreeCameraPushCount(){return g_freeCameraPushes.load(std::memory_order_relaxed);}

#ifdef GKMS_CAMERA_ONLY
    void SetCameraInputOnly(bool enabled) {
        g_cameraInputOnly.store(enabled, std::memory_order_release);
    }
#endif

    static bool FreeCameraWritesEnabled() {
#ifdef GKMS_CAMERA_ONLY
        if (g_cameraInputOnly.load(std::memory_order_acquire)) return false;
#endif
        return Config::enableFreeCamera;
    }


    inline void NoteTextSeen() { g_textDetoursSeen.fetch_add(1, std::memory_order_relaxed); }
    inline void NoteTextTranslated() { g_textDetoursTranslated.fetch_add(1, std::memory_order_relaxed); }

    // A bounded sample of the i18n calls that matched nothing. The count alone
    // says "the path runs"; these lines say which key shape the client uses, so
    // a data-side mismatch never has to be rediscovered from a screenshot.
    void NoteI18nMiss(const std::string& key, const std::string& value) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1, std::memory_order_relaxed) >= 8) return;
        Log::InfoFmt("i18n miss key=\"%s\" value=\"%s\"", key.c_str(), value.c_str());
    }

    UnityResolve::UnityType::String* environment_get_stacktrace() {
        /*
        static auto mtd = Il2cppUtils::GetMethod("mscorlib.dll", "System",
                                                 "Environment", "get_StackTrace");
        return mtd->Invoke<UnityResolve::UnityType::String*>();*/
        const auto pClass = Il2cppUtils::GetClass("mscorlib.dll", "System.Diagnostics",
                                                  "StackTrace");

        const auto ctor_mtd = Il2cppUtils::GetMethod("mscorlib.dll", "System.Diagnostics",
                                                     "StackTrace", ".ctor");
        const auto toString_mtd = Il2cppUtils::GetMethod("mscorlib.dll", "System.Diagnostics",
                                                         "StackTrace", "ToString");

        const auto klassInstance = pClass->New<void*>();
        ctor_mtd->Invoke<void>(klassInstance);
        return toString_mtd->Invoke<Il2cppString*>(klassInstance);
    }

    // Unity 6: DebugLogHandler.Internal_Log* is resolved as a managed method
    // through GetMethod(), so the generated IL2CPP function includes the
    // trailing MethodInfo* argument.
    DEFINE_HOOK(void, Internal_LogException, (void* ex, void* obj, void* mtd)) {
        Internal_LogException_Orig(ex, obj, mtd);
        static auto Exception_ToString = Il2cppUtils::GetMethod("mscorlib.dll", "System", "Exception", "ToString");
        Log::LogUnityLog(ANDROID_LOG_ERROR, "UnityLog - Internal_LogException:\n%s", Exception_ToString->Invoke<Il2cppString*>(ex)->ToString().c_str());
    }

    DEFINE_HOOK(void, Internal_Log, (int logType, int logOption, UnityResolve::UnityType::String* content, void* context, void* mtd)) {
        Internal_Log_Orig(logType, logOption, content, context, mtd);
        Log::LogUnityLog(ANDROID_LOG_VERBOSE, "Internal_Log:\n%s", content->ToString().c_str());
    }

    // The translation pack maps a few strings to themselves ("Ver. 3.5.0",
    // "TAP TO START "). Those are not translations: rewriting a label with
    // identical text on every sweep is wasted work and hides a real gap.
    inline bool LookupTranslation(const std::string& source, std::string* out) {
        return Local::GetGenericText(source, out) && *out != source;
    }

    bool IsNativeObjectAlive(void* obj) {
        if (!obj) {
            return false;
        }

        static const auto IsNativeObjectAliveMtd = Il2cppUtils::GetMethod(
            "UnityEngine.CoreModule.dll",
            "UnityEngine",
            "Object",
            "IsNativeObjectAlive",
            { "UnityEngine.Object" }
        );

        if (!IsNativeObjectAliveMtd || !IsNativeObjectAliveMtd->function) {
            return false;
        }

        using IsNativeObjectAliveFn = bool (*)(void* obj, void* method);
        const auto isNativeObjectAlive = reinterpret_cast<IsNativeObjectAliveFn>(
            IsNativeObjectAliveMtd->function
        );

        return isNativeObjectAlive(
            obj,
            IsNativeObjectAliveMtd->address
        );
    }

    UnityResolve::UnityType::Camera* mainCameraCache = nullptr;
    UnityResolve::UnityType::Transform* cameraTransformCache = nullptr;

    void CheckAndUpdateMainCamera(UnityResolve::UnityType::Camera* fallbackCamera = nullptr) {
        if (!FreeCameraWritesEnabled()) return;
        if (IsNativeObjectAlive(mainCameraCache) && IsNativeObjectAlive(cameraTransformCache)) return;

        // 优先使用游戏传入的真实相机（渲染回调 / FOV hook 捕获）。
        // 注意：不要用 UnityResolve 的 managed Invoke 直接调 Camera.get_main / get_transform，
        // Unity 6 下该调用缺少 MethodInfo* 参数，可能返回垃圾指针（崩溃根因）。
        if (!mainCameraCache || !IsNativeObjectAlive(mainCameraCache)) {
            mainCameraCache = fallbackCamera;
        }
        // 不再回退到 Camera.GetMain()/GetCurrent()：UnityResolve 的 managed Invoke 可能返回垃圾指针。
        // 相机只从游戏自己的调用捕获（EndCameraRendering 参数 / FOV hook / get_main hook）。
        // cameraTransformCache 由 Component.get_transform hook 在游戏调用时捕获。

        if (!mainCameraCache) {
            cameraTransformCache = nullptr;
        }
    }

    bool TryLookRotationQuat(const UnityResolve::UnityType::Vector3& forwardIn,
                             const UnityResolve::UnityType::Vector3& upIn,
                             UnityResolve::UnityType::Quaternion* outQuat);

    Il2cppUtils::Resolution_t GetResolution() {
        static auto GetResolution = Il2cppUtils::GetMethod("UnityEngine.CoreModule.dll", "UnityEngine",
                                                           "Screen", "get_currentResolution");
        return GetResolution->Invoke<Il2cppUtils::Resolution_t>();
    }

    Il2cppString* ToJsonStr(void* object) {
        static Il2cppString* (*toJsonStr)(void*) = nullptr;
		if (!toJsonStr) {
			toJsonStr = reinterpret_cast<Il2cppString * (*)(void*)>(Il2cppUtils::GetMethodPointer("Newtonsoft.Json.dll", "Newtonsoft.Json",
                "JsonConvert", "SerializeObject", { "*" }));
        }
        if (!toJsonStr) {
			return nullptr;
        }
		return toJsonStr(object);
    }

    DEFINE_HOOK(void, Unity_set_fieldOfView, (UnityResolve::UnityType::Camera* self, float value)) {
        if (FreeCameraWritesEnabled()) {
            // self 是游戏传的真实相机，直接捕获。
            // Cinemachine 每帧会把镜头参数应用到输出相机，这里拿到的就是实际游戏相机。
            if (self != mainCameraCache) {
                mainCameraCache = self;
                cameraTransformCache = nullptr;  // 相机变了，Transform 需要重新解析
            }
            if (self == mainCameraCache) {
                value = GKCamera::baseCamera.fov;
            }
        }
        Unity_set_fieldOfView_Orig(self, value);
    }

    DEFINE_HOOK(float, Unity_get_fieldOfView, (UnityResolve::UnityType::Camera* self)) {
        if (FreeCameraWritesEnabled()) {
            if (self != mainCameraCache) {
                mainCameraCache = self;
                cameraTransformCache = nullptr;
            }
            if (self == mainCameraCache) {
                static auto get_orthographic = reinterpret_cast<bool (*)(void*)>(Il2cppUtils::il2cpp_resolve_icall(
                        "UnityEngine.Camera::get_orthographic()"
                ));
                static auto set_orthographic = reinterpret_cast<bool (*)(void*, bool)>(Il2cppUtils::il2cpp_resolve_icall(
                        "UnityEngine.Camera::set_orthographic(System.Boolean)"
                ));

                for (const auto& i : UnityResolve::UnityType::Camera::GetAllCamera()) {
                    if (get_orthographic) {
                        // Log::DebugFmt("get_orthographic: %d", get_orthographic(i));
                    }
                    // set_orthographic(i, false);
                    Unity_set_fieldOfView_Orig(i, GKCamera::baseCamera.fov);
                }
                Unity_set_fieldOfView_Orig(self, GKCamera::baseCamera.fov);

                // Log::DebugFmt("main - get_orthographic: %d", get_orthographic(self));
                return GKCamera::baseCamera.fov;
            }
        }
        return Unity_get_fieldOfView_Orig(self);
    }

    // 从游戏自己的调用里捕获真实对象指针：
    // Camera.get_main / Component.get_transform 是带 MethodInfo* 尾参的 managed 方法，
    // 用 hook（而不是 UnityResolve 的 managed Invoke）才能拿到可靠结果。
#ifdef GKMS_WINDOWS
    // 陀螺仪模拟（PC 无陀螺仪），三层：
    //  1. GyroIcall   —— 替换 il2cpp icall 缓存指针提供假读数。不能 hook 原生 icall（Windows 上它们是 return 常量
    //                    的桩，被链接器 ICF 合并进 IsDebugBuild 等，实测 [Debug] 变 True、开场黑屏），也不能 hook
    //                    托管包装（PC 上被内联，实测一次不被调用）。
    //  2. GyroForceInit —— PC 把 IsPanoramaGyroDisabledOnPlatform() 内联成常量 true，控制器根本不创建，LateUpdate 里自己建。
    //  3. 两个方法体足够大、实测会被调用的托管 hook 放开 UI 闸门。
#define GYRO_LOG_ONCE(name) { static bool logged = false; if (!logged) { logged = true; Log::InfoFmt("[GyroEmu] %s called (emu=%d)", name, (int)Config::enableGyroEmu); } }

    DEFINE_HOOK(void, LiveScenePanoramaContentPresenter_Initialize, (void* self, void* screenRoot, bool isGyroSupported, void* mtd)) {
        GYRO_LOG_ONCE("PanoramaContentPresenter.Initialize");
        LiveScenePanoramaContentPresenter_Initialize_Orig(self, screenRoot, isGyroSupported || Config::enableGyroEmu, mtd);
    }

    DEFINE_HOOK(bool, Photography3DPresenter_get_IsGyroSupported, (void* self, void* mtd)) {
        GYRO_LOG_ONCE("Photography3DPresenter.IsGyroSupported");
        if (Config::enableGyroEmu) return true;
        return Photography3DPresenter_get_IsGyroSupported_Orig(self, mtd);
    }

    // PC 版把 LiveUtility.IsPanoramaGyroDisabledOnPlatform()（恒 true）内联成常量，CampusGyroController 的 InitializeAsync
    // 被整段跳过（log 证实 IsGyroAvailable 从未被查询），IsGyroReady 永远 false。Live 与拍摄各持有一个控制器，
    // 所以在构造函数 hook 里统一把它置成初始化完成态，再在两条链路各留一个“控制器为空就自己建”的兜底。
    // 字段偏移来自 3.3.0 il2cpp.h（CampusGyroController / VLGyro / LivePanoramaCameraManager）。
    namespace GyroForceInit {
        using Quaternion = UnityResolve::UnityType::Quaternion;
        template <typename T> T& F(void* obj, size_t off) { return *reinterpret_cast<T*>(reinterpret_cast<char*>(obj) + off); }

        struct Api {
            UnityResolve::Class* ctrlClass; UnityResolve::Class* gyroClass;
            void (*ctrlCtor)(void*, void*); void (*gyroCtor)(void*, void*); void (*gyroReset)(void*, void*);
            Quaternion* (*gyroRaw)(Quaternion*, void*, void*);
        };
        static const Api* GetApi() {
            static Api api{
                Il2cppUtils::GetClass("campus-submodule.Runtime.dll", "Campus.Common", "CampusGyroController"),
                Il2cppUtils::GetClass("vl-unity.Runtime.dll", "VL", "VLGyro"),
                reinterpret_cast<void (*)(void*, void*)>(Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Common", "CampusGyroController", ".ctor")),
                reinterpret_cast<void (*)(void*, void*)>(Il2cppUtils::GetMethodPointer("vl-unity.Runtime.dll", "VL", "VLGyro", ".ctor")),
                reinterpret_cast<void (*)(void*, void*)>(Il2cppUtils::GetMethodPointer("vl-unity.Runtime.dll", "VL", "VLGyro", "ResetRotation")),
                reinterpret_cast<Quaternion* (*)(Quaternion*, void*, void*)>(Il2cppUtils::GetMethodPointer("vl-unity.Runtime.dll", "VL", "VLGyro", "get_gyroRotationRaw")),
            };
            static const bool ok = [] {
                if (api.ctrlClass && api.gyroClass && api.ctrlCtor && api.gyroCtor && api.gyroReset && api.gyroRaw) return true;
                Log::ErrorFmt("[GyroEmu] force-init: missing class/method (%p %p %p %p %p %p)", api.ctrlClass, api.gyroClass, api.ctrlCtor, api.gyroCtor, api.gyroReset, api.gyroRaw);
                return false;
            }();
            return ok ? &api : nullptr;
        }

        // 把一个已构造的 CampusGyroController 直接置成“初始化完成”态（等价于它自己 InitializeAsync 成功后的状态）
        void InitController(void* ctrl) {
            auto api = GetApi();
            if (!api || !ctrl || F<bool>(ctrl, 0x18)) return;      // _initialized
            const Quaternion identity(0, 0, 0, 1);
            auto& gyro = F<void*>(ctrl, 0x10);                        // _gyro
            if (!gyro) { gyro = api->gyroClass->New<void*>(); api->gyroCtor(gyro, nullptr); }
            F<int>(gyro, 0x14) = 1;                                   // _updateType = Gyro
            F<bool>(gyro, 0x29) = true;                               // gyroSupported
            F<bool>(gyro, 0x2A) = true;                               // _defaultGyroEnable
            for (size_t off : {0x2C, 0x3C, 0x4C, 0x5C}) F<Quaternion>(gyro, off) = identity;
            F<bool>(gyro, 0x6C) = true;                               // _initialized
            F<bool>(gyro, 0x6D) = true;                               // _firstUpdate
            api->gyroReset(gyro, nullptr);
            Quaternion raw; api->gyroRaw(&raw, gyro, nullptr);
            F<Quaternion>(ctrl, 0x1C) = Quaternion(-raw.x, -raw.y, -raw.z, raw.w);  // _baseRotation = Inverse(raw)
            F<int>(ctrl, 0x2C) = INT_MIN;                             // _lastAccessFrame
            F<Quaternion>(ctrl, 0x30) = identity;                     // _rotation
            F<bool>(ctrl, 0x18) = true;                               // _initialized
            Log::InfoFmt("[GyroEmu] force-init done: controller %p gyro %p", ctrl, gyro);
        }

        void* NewController() {
            auto api = GetApi();
            if (!api) return nullptr;
            auto ctrl = api->ctrlClass->New<void*>();
            api->ctrlCtor(ctrl, nullptr);   // 构造函数 hook 会顺手 InitController
            InitController(ctrl);
            return ctrl;
        }
    }

    // 所有 CampusGyroController 一出生就初始化完成，Live / 拍摄 / 其他持有者都不用再关心 PC 上被跳过的 InitializeAsync
    DEFINE_HOOK(void, CampusGyroController_ctor, (void* self, void* mtd)) {
        CampusGyroController_ctor_Orig(self, mtd);
        if (Config::enableGyroEmu) GyroForceInit::InitController(self);
    }

    // Live：PC 版可能连控制器都没建，LateUpdate 里兜底
    DEFINE_HOOK(void, LivePanoramaCameraManager_LateUpdate, (void* self, void* mtd)) {
        if (Config::enableGyroEmu && self) {
            auto& ctrl = GyroForceInit::F<void*>(self, 0x60);        // _gyroController
            if (!ctrl) ctrl = GyroForceInit::NewController();
            else GyroForceInit::InitController(ctrl);
        }
        LivePanoramaCameraManager_LateUpdate_Orig(self, mtd);
    }

    // 拍摄：PhotographySceneManager 把控制器交给 PhotographyActivityController，这里是它进相机控制器的唯一入口
    DEFINE_HOOK(void, PhotographyActivityController_Initialize, (void* self, void* volumeProfile, void* gyroController, float arg, void* mtd)) {
        if (Config::enableGyroEmu) {
            if (!gyroController) gyroController = GyroForceInit::NewController();
            else GyroForceInit::InitController(gyroController);
        }
        PhotographyActivityController_Initialize_Orig(self, volumeProfile, gyroController, arg, mtd);
    }
    // PC 版 MSVC 把 SystemInfo.supportsGyroscope / Gyroscope.* 这些托管包装内联进了调用方，hook 函数本体拦不到。
    // il2cpp 的 icall 包装里有一个 static 缓存指针（_il2cpp_icall_func），内联后所有副本共用同一个变量，
    // 直接把这个变量改成我们的函数即可，不碰任何机器码，也不受链接器 ICF 合并影响。
    namespace GyroIcall {
        using Quaternion = UnityResolve::UnityType::Quaternion;
        using Vector3 = UnityResolve::UnityType::Vector3;
        bool (*orig_IsGyroAvailable)() = nullptr;
        bool (*orig_getEnabled)(int) = nullptr;
        void (*orig_setEnabled)(int, bool) = nullptr;
        void (*orig_attitude)(int, Quaternion*) = nullptr;
        void (*orig_gravity)(int, Vector3*) = nullptr;

        bool IsGyroAvailable() {
            GYRO_LOG_ONCE("icall SystemInfo.IsGyroAvailable");
            if (Config::enableGyroEmu) return true;
            return orig_IsGyroAvailable ? orig_IsGyroAvailable() : false;
        }
        bool getEnabled(int idx) {
            GYRO_LOG_ONCE("icall Gyroscope.getEnabled");
            if (Config::enableGyroEmu) return true;
            return orig_getEnabled ? orig_getEnabled(idx) : false;
        }
        void setEnabled(int idx, bool v) {
            GYRO_LOG_ONCE("icall Gyroscope.setEnabled");
            if (Config::enableGyroEmu) return;   // Windows 无传感器对象，原生实现解空指针
            if (orig_setEnabled) orig_setEnabled(idx, v);
        }
        void attitude(int idx, Quaternion* ret) {
            GYRO_LOG_ONCE("icall Gyroscope.attitude");
            if (Config::enableGyroEmu) { *ret = GyroEmu::Attitude(); return; }
            if (orig_attitude) orig_attitude(idx, ret); else *ret = Quaternion(0, 0, 0, 1);
        }
        void gravity(int idx, Vector3* ret) {
            GYRO_LOG_ONCE("icall Gyroscope.gravity");
            if (Config::enableGyroEmu) { *ret = GyroEmu::Gravity(); return; }
            if (orig_gravity) orig_gravity(idx, ret); else *ret = Vector3(0, 0, 0);
        }

        // 在 icall 包装函数体里找 `mov rXX,[rip+disp]; test rXX,rXX` 定位缓存变量，写入替换函数
        template <typename F>
        void Patch(const char* label, void* wrapper, F** origOut, F* replacement, const char* icallName) {
            *origOut = reinterpret_cast<F*>(Il2cppUtils::il2cpp_resolve_icall(icallName));
            if (!wrapper) { Log::ErrorFmt("[GyroEmu] %s: wrapper not found", label); return; }
            auto p = reinterpret_cast<uint8_t*>(wrapper);
            for (int i = 0; i < 0x80; i++) {
                if (p[i] != 0x48 || p[i + 1] != 0x8B || (p[i + 2] & 0xC7) != 0x05) continue;
                const int reg = (p[i + 2] >> 3) & 7;
                const uint8_t testModrm = 0xC0 | (reg << 3) | reg;
                bool ok = false;
                for (int j = i + 7; j <= i + 7 + 8; j++)
                    if (p[j] == 0x48 && p[j + 1] == 0x85 && p[j + 2] == testModrm) { ok = true; break; }
                if (!ok) continue;
                auto cache = reinterpret_cast<void**>(p + i + 7 + *reinterpret_cast<int32_t*>(p + i + 3));
                MEMORY_BASIC_INFORMATION mbi{};
                if (!VirtualQuery(cache, &mbi, sizeof(mbi)) || !(mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY))) {
                    Log::ErrorFmt("[GyroEmu] %s: cache %p not writable", label, cache); return;
                }
                Log::InfoFmt("[GyroEmu] %s: icall cache %p (was %p, orig %p) -> %p", label, cache, *cache, *origOut, replacement);
                *cache = reinterpret_cast<void*>(replacement);
                return;
            }
            Log::ErrorFmt("[GyroEmu] %s: icall cache pattern not found at %p", label, wrapper);
        }

        void Install() {
            Patch("IsGyroAvailable", Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine", "SystemInfo", "IsGyroAvailable"),
                  &orig_IsGyroAvailable, &IsGyroAvailable, "UnityEngine.SystemInfo::IsGyroAvailable()");
            Patch("getEnabled_Internal", Il2cppUtils::GetMethodPointer("UnityEngine.InputLegacyModule.dll", "UnityEngine", "Gyroscope", "getEnabled_Internal"),
                  &orig_getEnabled, &getEnabled, "UnityEngine.Gyroscope::getEnabled_Internal(System.Int32)");
            Patch("setEnabled_Internal", Il2cppUtils::GetMethodPointer("UnityEngine.InputLegacyModule.dll", "UnityEngine", "Gyroscope", "setEnabled_Internal"),
                  &orig_setEnabled, &setEnabled, "UnityEngine.Gyroscope::setEnabled_Internal(System.Int32,System.Boolean)");
            Patch("attitude_Internal_Injected", Il2cppUtils::GetMethodPointer("UnityEngine.InputLegacyModule.dll", "UnityEngine", "Gyroscope", "attitude_Internal_Injected"),
                  &orig_attitude, &attitude, "UnityEngine.Gyroscope::attitude_Internal_Injected(System.Int32,UnityEngine.Quaternion&)");
            Patch("gravity_Internal_Injected", Il2cppUtils::GetMethodPointer("UnityEngine.InputLegacyModule.dll", "UnityEngine", "Gyroscope", "gravity_Internal_Injected"),
                  &orig_gravity, &gravity, "UnityEngine.Gyroscope::gravity_Internal_Injected(System.Int32,UnityEngine.Vector3&)");
        }
    }
#endif

    DEFINE_HOOK(UnityResolve::UnityType::Camera*, Camera_get_main, (void* mtd)) {
        auto ret = Camera_get_main_Orig(mtd);
#ifdef GKMS_HOSTED
        void* result = ret;
        if (GkmsHosted::NotifyMainCamera(&result))
            return static_cast<UnityResolve::UnityType::Camera*>(result);
#endif
        if (FreeCameraWritesEnabled() && ret && ret != mainCameraCache) {
            mainCameraCache = ret;
            cameraTransformCache = nullptr;
        }
        return ret;
    }

    DEFINE_HOOK(UnityResolve::UnityType::Transform*, Component_get_transform, (void* self, void* mtd)) {
        auto ret = Component_get_transform_Orig(self, mtd);
        if (FreeCameraWritesEnabled() && mainCameraCache && self == mainCameraCache) {
            cameraTransformCache = ret;
        }
        return ret;
    }

    UnityResolve::UnityType::Transform* cacheTrans = nullptr;
    UnityResolve::UnityType::Quaternion cacheRotation{};
    UnityResolve::UnityType::Vector3 cachePosition{};
    UnityResolve::UnityType::Vector3 cacheForward{};
    UnityResolve::UnityType::Vector3 cacheLookAt{};

    // 计算当前模式下的相机位置/朝向。返回 false 表示暂不可用（NaN/目标丢失）。
    bool ComputeFreeCameraPose(UnityResolve::UnityType::Vector3* pos, UnityResolve::UnityType::Quaternion* rot) {
        using Vector3 = UnityResolve::UnityType::Vector3;
        using Quaternion = UnityResolve::UnityType::Quaternion;

        Vector3 lookAt{};
        switch (GKCamera::GetCameraMode()) {
            case GKCamera::CameraMode::FREE: {
                *pos = GKCamera::baseCamera.GetPos();
                lookAt = GKCamera::baseCamera.GetLookAt();
            } break;
            case GKCamera::CameraMode::FIRST_PERSON: {
                if (!cacheTrans || !IsNativeObjectAlive(cacheTrans)) return false;
                *pos = GKCamera::CalcFirstPersonPosition(cachePosition, cacheForward, GKCamera::firstPersonPosOffset);
                lookAt = cacheLookAt;
            } break;
            case GKCamera::CameraMode::FOLLOW: {
                lookAt = GKCamera::CalcFollowModeLookAt(cachePosition, GKCamera::followPosOffset);
                *pos = GKCamera::CalcPositionFromLookAt(lookAt, GKCamera::followPosOffset);
            } break;
            default:
                return false;
        }

        if (!std::isfinite(pos->x) || !std::isfinite(pos->y) || !std::isfinite(pos->z) ||
            !std::isfinite(lookAt.x) || !std::isfinite(lookAt.y) || !std::isfinite(lookAt.z)) {
            return false;
        }

        const auto forward = Vector3(lookAt.x - pos->x, lookAt.y - pos->y, lookAt.z - pos->z);
        return TryLookRotationQuat(forward, Vector3(0, 1, 0), rot);
    }

    bool IsCameraControlTransform(void* self) {
        if (!self || !cameraTransformCache) return false;
        return self == cameraTransformCache;
    }

    // Cinemachine 把最终相机状态写入 Unity 相机的唯一入口（CinemachineBrain.PushStateToUnityCamera）。
    // CameraState 是大结构体，按值传递时经隐藏指针传入（hook 的 state 参数即指向该副本），
    // 直接改副本，游戏会用自己内部的原生路径应用——不需要调用任何 Transform API，绝对安全。
    // 字段偏移来自 hook-reference dump.cs：
    //   0x00 Lens.FieldOfView | 0x48 RawPosition | 0x54 RawOrientation
    //   0x64 PositionDampingBypass | 0x74 PositionCorrection | 0x80 OrientationCorrection
    DEFINE_HOOK(void, CinemachineBrain_PushStateToUnityCamera, (void* self, void* state, void* mtd)) {
#ifdef GKMS_HOSTED
        const auto vrDispatch = GkmsHosted::BeforeCameraRenderPush(self, state);
        if (!vrDispatch.active && FreeCameraWritesEnabled() && state) {
#else
        if (FreeCameraWritesEnabled() && state) {
#endif
            CheckAndUpdateMainCamera();

            using Vector3 = UnityResolve::UnityType::Vector3;
            using Quaternion = UnityResolve::UnityType::Quaternion;
            auto* rawPos = reinterpret_cast<Vector3*>(static_cast<unsigned char*>(state) + 0x48);
            auto* rawRot = reinterpret_cast<Quaternion*>(static_cast<unsigned char*>(state) + 0x54);
            auto* damping = reinterpret_cast<Vector3*>(static_cast<unsigned char*>(state) + 0x64);
            auto* posCorr = reinterpret_cast<Vector3*>(static_cast<unsigned char*>(state) + 0x74);
            auto* rotCorr = reinterpret_cast<Quaternion*>(static_cast<unsigned char*>(state) + 0x80);
            auto* fov = reinterpret_cast<float*>(static_cast<unsigned char*>(state) + 0x00);

            if (ComputeFreeCameraPose(rawPos, rawRot)) {
                g_freeCameraPushes.fetch_add(1,std::memory_order_relaxed);
                *damping = Vector3(0, 0, 0);
                *posCorr = Vector3(0, 0, 0);
                *rotCorr = Quaternion(0, 0, 0, 1);
                *fov = GKCamera::baseCamera.fov;
            }
        }

        CinemachineBrain_PushStateToUnityCamera_Orig(self, state, mtd);
#ifdef GKMS_HOSTED
        GkmsHosted::AfterCameraRenderPush(vrDispatch, self);
#endif
    }

    // Cinemachine 3（Unity 6）用 SetPositionAndRotation 一次性写相机位置+旋转，
    // set_position/set_rotation 拦截不到相机，必须在这里接管。
    DEFINE_HOOK(void, Unity_SetPositionAndRotation_Injected, (UnityResolve::UnityType::Transform* self,
                                                              UnityResolve::UnityType::Vector3* position,
                                                              UnityResolve::UnityType::Quaternion* rotation)) {
        if (FreeCameraWritesEnabled()) {
            CheckAndUpdateMainCamera();

            const auto isControl = IsCameraControlTransform(self);
            if (isControl) {
                UnityResolve::UnityType::Vector3 pos{};
                UnityResolve::UnityType::Quaternion rot{};
                if (ComputeFreeCameraPose(&pos, &rot)) {
                    *position = pos;
                    *rotation = rot;
                }
            }
        }

        Unity_SetPositionAndRotation_Injected_Orig(self, position, rotation);
#ifdef GKMS_HOSTED
        GkmsHosted::NotifyCameraWrite(GAKULOCALIFY_CAMERA_WORLD_POSE, self);
#endif
    }

    // 兜底：游戏若用局部坐标写相机（rig 挂载场景），位置同样接管。
    DEFINE_HOOK(void, Unity_set_localPosition_Injected, (UnityResolve::UnityType::Transform* self,
                                                         UnityResolve::UnityType::Vector3* data)) {
        if (FreeCameraWritesEnabled()) {
            CheckAndUpdateMainCamera();

            const auto isControl = IsCameraControlTransform(self);
            if (isControl) {
                const auto cameraMode = GKCamera::GetCameraMode();
                if (cameraMode == GKCamera::CameraMode::FIRST_PERSON) {
                    if (cacheTrans && IsNativeObjectAlive(cacheTrans)) {
                        *data = GKCamera::CalcFirstPersonPosition(cachePosition, cacheForward, GKCamera::firstPersonPosOffset);
                    }
                }
                else if (cameraMode == GKCamera::CameraMode::FOLLOW) {
                    auto newLookAtPos = GKCamera::CalcFollowModeLookAt(cachePosition, GKCamera::followPosOffset);
                    auto pos = GKCamera::CalcPositionFromLookAt(newLookAtPos, GKCamera::followPosOffset);
                    data->x = pos.x;
                    data->y = pos.y;
                    data->z = pos.z;
                }
                else {
                    auto& origCameraPos = GKCamera::baseCamera.pos;
                    data->x = origCameraPos.x;
                    data->y = origCameraPos.y;
                    data->z = origCameraPos.z;
                }
            }
        }

        Unity_set_localPosition_Injected_Orig(self, data);
#ifdef GKMS_HOSTED
        GkmsHosted::NotifyCameraWrite(GAKULOCALIFY_CAMERA_LOCAL_POSITION, self);
#endif
    }

    DEFINE_HOOK(void, Unity_set_rotation_Injected, (UnityResolve::UnityType::Transform* self, UnityResolve::UnityType::Quaternion* value)) {
        if (FreeCameraWritesEnabled()) {
            const auto isControl = IsCameraControlTransform(self);
            if (isControl) {
                const auto cameraMode = GKCamera::GetCameraMode();
                if (cameraMode == GKCamera::CameraMode::FIRST_PERSON) {
                    if (cacheTrans && IsNativeObjectAlive(cacheTrans)) {
                        if (GKCamera::GetFirstPersonRoll() == GKCamera::FirstPersonRoll::ENABLE_ROLL) {
                            *value = cacheRotation;
                        }
                        else {
                            static GakumasLocal::Misc::FixedSizeQueue<float> recordsY(60);
                            const auto newY = GKCamera::CheckNewY(cacheLookAt, true, recordsY);
                            UnityResolve::UnityType::Vector3 newCacheLookAt{cacheLookAt.x, newY, cacheLookAt.z};
                            const auto pos = GKCamera::CalcFirstPersonPosition(
                                cachePosition, cacheForward, GKCamera::firstPersonPosOffset);
                            UnityResolve::UnityType::Quaternion q{};
                            const auto forward = UnityResolve::UnityType::Vector3(
                                newCacheLookAt.x - pos.x, newCacheLookAt.y - pos.y, newCacheLookAt.z - pos.z);
                            if (TryLookRotationQuat(forward, UnityResolve::UnityType::Vector3(0, 1, 0), &q)) {
                                *value = q;
                            }
                        }
                    }
                }
                else if (cameraMode == GKCamera::CameraMode::FOLLOW) {
                    auto newLookAtPos = GKCamera::CalcFollowModeLookAt(cachePosition,
                                                                       GKCamera::followPosOffset, true);
                    const auto pos = GKCamera::CalcPositionFromLookAt(newLookAtPos, GKCamera::followPosOffset);
                    UnityResolve::UnityType::Quaternion q{};
                    const auto forward = UnityResolve::UnityType::Vector3(
                        newLookAtPos.x - pos.x, newLookAtPos.y - pos.y, newLookAtPos.z - pos.z);
                    if (TryLookRotationQuat(forward, UnityResolve::UnityType::Vector3(0, 1, 0), &q)) {
                        *value = q;
                    }
                }
                else {
                    auto& origCameraLookat = GKCamera::baseCamera.lookAt;
                    auto& origCameraPos = GKCamera::baseCamera.pos;
                    UnityResolve::UnityType::Quaternion q{};
                    const auto forward = UnityResolve::UnityType::Vector3(
                        origCameraLookat.x - origCameraPos.x,
                        origCameraLookat.y - origCameraPos.y,
                        origCameraLookat.z - origCameraPos.z);
                    if (TryLookRotationQuat(forward, UnityResolve::UnityType::Vector3(0, 1, 0), &q)) {
                        *value = q;
                    }
                }
            }
        }
        Unity_set_rotation_Injected_Orig(self, value);
#ifdef GKMS_HOSTED
        GkmsHosted::NotifyCameraWrite(GAKULOCALIFY_CAMERA_WORLD_ROTATION, self);
#endif
    }

    DEFINE_HOOK(void, Unity_set_position_Injected, (UnityResolve::UnityType::Transform* self, UnityResolve::UnityType::Vector3* data)) {
        if (FreeCameraWritesEnabled()) {
            CheckAndUpdateMainCamera();

            const auto isControl = IsCameraControlTransform(self);
            if (isControl) {
                const auto cameraMode = GKCamera::GetCameraMode();
                if (cameraMode == GKCamera::CameraMode::FIRST_PERSON) {
                    if (cacheTrans && IsNativeObjectAlive(cacheTrans)) {
                        *data = GKCamera::CalcFirstPersonPosition(cachePosition, cacheForward, GKCamera::firstPersonPosOffset);
                    }

                }
                else if (cameraMode == GKCamera::CameraMode::FOLLOW) {
                    auto newLookAtPos = GKCamera::CalcFollowModeLookAt(cachePosition, GKCamera::followPosOffset);
                    auto pos = GKCamera::CalcPositionFromLookAt(newLookAtPos, GKCamera::followPosOffset);
                    data->x = pos.x;
                    data->y = pos.y;
                    data->z = pos.z;
                }
                else {
                    //Log::DebugFmt("MainCamera set pos: %f, %f, %f", data->x, data->y, data->z);
                    auto& origCameraPos = GKCamera::baseCamera.pos;
                    data->x = origCameraPos.x;
                    data->y = origCameraPos.y;
                    data->z = origCameraPos.z;
                }
            }
        }

        Unity_set_position_Injected_Orig(self, data);
#ifdef GKMS_HOSTED
        GkmsHosted::NotifyCameraWrite(GAKULOCALIFY_CAMERA_WORLD_POSITION, self);
#endif
    }

    // 用 forward/up 构造 Unity 兼容的四元数（等价 Quaternion.LookRotation）。
    // 返回 false 表示 forward 与 up 平行（垂直看天/看地），此时不应写入旋转，保持当前朝向。
    bool TryLookRotationQuat(const UnityResolve::UnityType::Vector3& forwardIn,
                             const UnityResolve::UnityType::Vector3& upIn,
                             UnityResolve::UnityType::Quaternion* outQuat) {
        using Vector3 = UnityResolve::UnityType::Vector3;
        using Quaternion = UnityResolve::UnityType::Quaternion;

        Vector3 forward = forwardIn;
        const auto fwdLenSq = forward.x * forward.x + forward.y * forward.y + forward.z * forward.z;
        if (fwdLenSq < 1e-8f) {
            return false;
        }
        const auto invFwdLen = 1.0f / std::sqrt(fwdLenSq);
        forward = Vector3(forward.x * invFwdLen, forward.y * invFwdLen, forward.z * invFwdLen);

        Vector3 right = Vector3(
            upIn.y * forward.z - upIn.z * forward.y,
            upIn.z * forward.x - upIn.x * forward.z,
            upIn.x * forward.y - upIn.y * forward.x);
        const auto rightLenSq = right.x * right.x + right.y * right.y + right.z * right.z;
        if (rightLenSq < 1e-8f) {
            return false;
        }
        const auto invRightLen = 1.0f / std::sqrt(rightLenSq);
        right = Vector3(right.x * invRightLen, right.y * invRightLen, right.z * invRightLen);

        const Vector3 up = Vector3(
            forward.y * right.z - forward.z * right.y,
            forward.z * right.x - forward.x * right.z,
            forward.x * right.y - forward.y * right.x);

        // 旋转矩阵列向量（right/up/forward）-> 标准矩阵转四元数
        const float m00 = right.x, m01 = up.x, m02 = forward.x;
        const float m10 = right.y, m11 = up.y, m12 = forward.y;
        const float m20 = right.z, m21 = up.z, m22 = forward.z;

        const float tr = m00 + m11 + m22;
        if (tr > 0.0f) {
            const float s = std::sqrt(tr + 1.0f) * 2.0f;
            *outQuat = Quaternion((m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s);
            return true;
        }
        if (m00 > m11 && m00 > m22) {
            const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
            *outQuat = Quaternion(0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s);
            return true;
        }
        if (m11 > m22) {
            const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
            *outQuat = Quaternion((m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s);
            return true;
        }
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        *outQuat = Quaternion((m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s);
        return true;
    }

#ifdef GKMS_WINDOWS
    DEFINE_HOOK(void*, InternalSetOrientationAsync, (void* retstr, void* self, int type, void* c, void* tc, void* mtd)) {
        switch (Config::gameOrientation) {
        case 1: type = 0x2; break;  // FixedPortrait
        case 2: type = 0x3; break;  // FixedLandscape
        default: break;
        }
        return InternalSetOrientationAsync_Orig(retstr, self, type, c, tc, mtd);
    }
#else
    DEFINE_HOOK(void*, InternalSetOrientationAsync, (void* self, int type, void* c, void* tc, void* mtd)) {
        switch (Config::gameOrientation) {
        case 1: type = 0x2; break;  // FixedPortrait
        case 2: type = 0x3; break;  // FixedLandscape
        default: break;
        }
        return InternalSetOrientationAsync_Orig(self, type, c, tc, mtd);
    }
#endif

    DEFINE_HOOK(void, EndCameraRendering, (void* ctx, void* camera, void* method)) {
        EndCameraRendering_Orig(ctx, camera, method);
#ifdef GKMS_HOSTED
        if (GkmsHosted::NotifyEndCamera(camera)) return;
#endif

        if (FreeCameraWritesEnabled()) {
            // Camera.main 可能拿不到 3.0.0 实际渲染相机，用当前正在渲染的相机兜底
            CheckAndUpdateMainCamera(static_cast<UnityResolve::UnityType::Camera*>(camera));
            if (mainCameraCache && IsNativeObjectAlive(mainCameraCache)) {
                // 注意：不能在渲染回调里写相机 Transform（UnityPlayer 会崩），
                // 位置/朝向由独立驱动线程负责，这里只保留 FOV/近裁剪等属性设置。
                Unity_set_fieldOfView_Orig(mainCameraCache, GKCamera::baseCamera.fov);
                if (GKCamera::GetCameraMode() == GKCamera::CameraMode::FIRST_PERSON) {
                    mainCameraCache->SetNearClipPlane(0.001f);
                }
            }
        }
    }

    DEFINE_HOOK(void, Unity_set_targetFrameRate, (int value)) {
        const auto configFps = Config::targetFrameRate;
        return Unity_set_targetFrameRate_Orig(configFps == 0 ? value: configFps);
    }

    std::unordered_map<void*, std::string> loadHistory{};


    DEFINE_HOOK(void*, AssetBundle_LoadAsset, (void* self, Il2cppString* name, void* type)) {
        auto result = AssetBundle_LoadAsset_Orig(self, name, type);
        if (name) {
            result = ReplaceTextureOrSpriteAsset(result, name->ToString());
        }
        return result;
    }

    DEFINE_HOOK(void*, AssetBundle_LoadAssetAsync, (void* self, Il2cppString* name, void* type)) {
        // Log::InfoFmt("AssetBundle_LoadAssetAsync: %s, type: %s", name->ToString().c_str());
        auto ret = AssetBundle_LoadAssetAsync_Orig(self, name, type);
        if (ret && name) {
            loadHistory.emplace(ret, name->ToString());
        }
        return ret;
    }

    DEFINE_HOOK(void*, AssetBundleRequest_GetResult, (void* self)) {
        auto result = AssetBundleRequest_GetResult_Orig(self);
        if (const auto iter = loadHistory.find(self); iter != loadHistory.end()) {
            const auto name = iter->second;
            loadHistory.erase(iter);

            // const auto assetClass = Il2cppUtils::get_class_from_instance(result);
            // Log::InfoFmt("AssetBundleRequest_GetResult: %s, type: %s", name.c_str(), static_cast<Il2CppClassHead*>(assetClass)->name);
            result = ReplaceTextureOrSpriteAsset(result, name);
        }
        return result;
    }

    DEFINE_HOOK(void*, AssetBundleRequest_get_asset, (void* self)) {
        std::string name;
        if (const auto iter = loadHistory.find(self); iter != loadHistory.end()) {
            name = iter->second;
            loadHistory.erase(iter);
        }

        auto result = AssetBundleRequest_get_asset_Orig(self);
        if (!name.empty()) {
            result = ReplaceTextureOrSpriteAsset(result, name);
        }
        return result;
    }

    DEFINE_HOOK(void*, AssetBundleRequest_get_allAssets, (void* self)) {
        auto result = AssetBundleRequest_get_allAssets_Orig(self);
        ReplaceAllAssetTextures(result);
        return result;
    }

    DEFINE_HOOK(void*, Resources_Load, (Il2cppString* path, void* systemTypeInstance)) {
        auto ret = Resources_Load_Orig(path, systemTypeInstance);

        // if (ret) Log::DebugFmt("Resources_Load: %s, type: %s", path->ToString().c_str(), Il2cppUtils::get_class_from_instance(ret)->name);
        if (path) {
            ret = ReplaceTextureOrSpriteAsset(ret, path->ToString());
        }

        return ret;
    }

    DEFINE_HOOK(void*, Sprite_get_texture, (void* self)) {
        return ReplaceSpriteTexture(Sprite_get_texture_Orig(self));
    }

    DEFINE_HOOK(void, Image_set_sprite, (void* self, void* sprite)) {
        Image_set_sprite_Orig(self, ReplaceSpriteAssetByTextureName(sprite));
    }

    DEFINE_HOOK(void, Image_set_overrideSprite, (void* self, void* sprite)) {
        Image_set_overrideSprite_Orig(self, ReplaceSpriteAssetByTextureName(sprite));
    }

    DEFINE_HOOK(void, CanvasRenderer_SetTexture, (void* self, void* texture)) {
        CanvasRenderer_SetTexture_Orig(
            self,
            ReplaceTextureOrSpriteByObjectName(texture)
        );
    }

    DEFINE_HOOK(void, SpriteRenderer_set_sprite, (void* self, void* sprite)) {
        SpriteRenderer_set_sprite_Orig(self, ReplaceSpriteAssetByTextureName(sprite));
    }

    DEFINE_HOOK(void, I18nHelper_SetUpI18n, (void* self, Il2cppString* lang, Il2cppString* localizationText, int keyComparison)) {
        // Log::InfoFmt("SetUpI18n lang: %s, key: %d text: %s", lang->ToString().c_str(), keyComparison, localizationText->ToString().c_str());
        // TODO 此处为 dump 原文 csv
        I18nHelper_SetUpI18n_Orig(self, lang, localizationText, keyComparison);
    }

    DEFINE_HOOK(void, I18nHelper_SetValue, (void* self, Il2cppString* key, Il2cppString* value)) {
        // Bounded sample: without it a 0-of-7015 match rate cannot be told apart
        // from "the detour never sees display text at all".
        const auto sample = g_i18nDetoursSeen.load(std::memory_order_relaxed);
        if (sample < 8 && key && value) {
            Log::InfoFmt("[i18n] sample #%llu key=\"%s\" value=\"%s\"", sample,
                         key->ToString().c_str(), value->ToString().c_str());
        }
        g_i18nDetoursSeen.fetch_add(1, std::memory_order_relaxed);
        std::string local;
        if (Local::GetI18n(key->ToString(), &local)) {
            g_i18nDetoursTranslated.fetch_add(1, std::memory_order_relaxed);
            I18nHelper_SetValue_Orig(self, key, UnityResolve::UnityType::String::New(local));
            return;
        }
        // The installed client also routes plain display text through this call,
        // and that text is indexed by its source string rather than by the
        // dotted keys localisation.json uses. Try the value before giving up:
        // title-screen buttons ("データ連携", "メニュー") only arrive this way.
        if (value) {
            const auto source = value->ToString();
            if (LookupTranslation(source, &local)) {
                g_i18nDetoursTranslated.fetch_add(1, std::memory_order_relaxed);
                I18nHelper_SetValue_Orig(self, key, Il2cppString::New(local));
                return;
            }
            NoteI18nMiss(key->ToString(), source);
        }
        Local::DumpI18nItem(key->ToString(), value ? value->ToString() : std::string());
        if (Config::textTest) {
            I18nHelper_SetValue_Orig(self, key, Il2cppString::New("[I18]" + (value ? value->ToString() : std::string())));
        }
        else {
            I18nHelper_SetValue_Orig(self, key, value);
        }
    }

#ifdef GKMS_WINDOWS
    struct TransparentStringHash : std::hash<std::wstring_view>
    {
        using is_transparent = void;
    };

    typedef std::unordered_set<std::wstring, TransparentStringHash, std::equal_to<void>> AssetPathsType;
    std::map<std::string, AssetPathsType> CustomAssetBundleAssetPaths;
    std::unordered_map<std::string, Il2CppGCHandle> CustomAssetBundleHandleMap{};
    std::list<std::string> g_extra_assetbundle_paths{};

    void LoadExtraAssetBundle() {
        using Il2CppString = UnityResolve::UnityType::String;

        g_extra_assetbundle_paths.clear();
        for (const auto& root : LocalifyData::Roots(LocalifyData::Kind::Translation)) {
            const auto file = root / LocalifyData::NativePath("local-files/gakumasassets");
            LocalifyData::CheckNoReparse(file);
            if (std::filesystem::is_regular_file(file)) g_extra_assetbundle_paths.push_back(LocalifyData::Utf8(file));
        }
        // Deactivate old bundle entries when selecting another resource set.
        // Unload(false) retains instantiated assets while allowing the same
        // bundle name to be loaded from the newly selected pack.
        static auto UnloadBundle = Il2cppUtils::GetMethod("UnityEngine.AssetBundleModule.dll", "UnityEngine", "AssetBundle", "Unload", {"System.Boolean"});
        for (auto it = CustomAssetBundleHandleMap.begin(); it != CustomAssetBundleHandleMap.end();) {
            if (std::find(g_extra_assetbundle_paths.begin(), g_extra_assetbundle_paths.end(), it->first) != g_extra_assetbundle_paths.end()) { ++it; continue; }
            if (UnloadBundle) {
                const auto bundle = UnityResolve::Invoke<void*>("il2cpp_gchandle_get_target", it->second);
                if (bundle) UnloadBundle->Invoke<void>(bundle, false);
            }
            UnityResolve::Invoke<void>("il2cpp_gchandle_free", it->second);
            CustomAssetBundleAssetPaths.erase(it->first);
            it = CustomAssetBundleHandleMap.erase(it);
        }
        if (g_extra_assetbundle_paths.empty()) {
            return;
        }
        // CustomAssetBundleHandleMap.clear();
        // CustomAssetBundleAssetPaths.clear();
        // assert(!ExtraAssetBundleHandle && ExtraAssetBundleAssetPaths.empty());

        static auto AssetBundle_GetAllAssetNames = Il2cppUtils::GetMethod(
            "UnityEngine.AssetBundleModule.dll",
            "UnityEngine",
            "AssetBundle",
            "GetAllAssetNames"
        );

        for (const auto& i : g_extra_assetbundle_paths) {
            if (CustomAssetBundleHandleMap.contains(i)) continue;

            const auto extraAssetBundle = WinHooks::LoadAssetBundle(LocalifyData::NativePath(i));
            if (extraAssetBundle)
            {
                const auto allAssetPaths = AssetBundle_GetAllAssetNames->Invoke<void*>(extraAssetBundle);
                AssetPathsType assetPath{};
                Il2cppUtils::iterate_IEnumerable<Il2CppString*>(allAssetPaths, [&assetPath](Il2CppString* path)
                    {
                        // ExtraAssetBundleAssetPaths.emplace(path->start_char);
                        // printf("Asset loaded: %ls\n", path->start_char);
                        assetPath.emplace(path->start_char);
                    });
                CustomAssetBundleAssetPaths.emplace(i, assetPath);
                const auto bundleHandle = UnityResolve::Invoke<Il2CppGCHandle>("il2cpp_gchandle_new", extraAssetBundle, false);
                CustomAssetBundleHandleMap.emplace(i, bundleHandle);
            }
            else
            {
                Log::ErrorFmt("Cannot load asset bundle: %s\n", i.c_str());
            }
        }
    }

    Il2CppGCHandle GetBundleHandleByAssetName(std::wstring assetName) {
        for (const auto& key : g_extra_assetbundle_paths) {
            const auto found = CustomAssetBundleAssetPaths.find(key);
            if (found == CustomAssetBundleAssetPaths.end()) continue;
            for (const auto& m : found->second) {
                if (std::equal(m.begin(), m.end(), assetName.begin(), assetName.end(),
                    [](wchar_t c1, wchar_t c2) {
                        return std::tolower(c1, std::locale()) == std::tolower(c2, std::locale());
                    })) {
                    return CustomAssetBundleHandleMap.at(key);
                }
            }
        }
        return nullptr;
    }

    Il2CppGCHandle GetBundleHandleByAssetName(std::string assetName) {
        const auto utf16 = Misc::ToUTF16(assetName);
        return GetBundleHandleByAssetName(std::wstring(utf16.begin(), utf16.end()));
    }

    Il2CppGCHandle ReplaceFontHandle = nullptr;

    void* GetReplaceFont() {
        static auto FontClass = Il2cppUtils::GetClass("UnityEngine.TextRenderingModule.dll", "UnityEngine", "Font");
        static auto Font_Type = UnityResolve::Invoke<Il2cppUtils::Il2CppReflectionType*>("il2cpp_type_get_object",
            UnityResolve::Invoke<void*>("il2cpp_class_get_type", FontClass->address));

        using Il2CppString = UnityResolve::UnityType::String;
        const auto fontPath = "assets/fonts/gkamszhfontmix.otf";

        void* replaceFont{};
        const auto bundleHandle = GetBundleHandleByAssetName(fontPath);
        if (bundleHandle)
        {
            if (ReplaceFontHandle)
            {
                replaceFont = UnityResolve::Invoke<void*>("il2cpp_gchandle_get_target", ReplaceFontHandle);
                // 加载场景时会被 Resources.UnloadUnusedAssets 干掉，且不受 DontDestroyOnLoad 影响，暂且判断是否存活，并在必要的时候重新加载
                // TODO: 考虑挂载到 GameObject 上
                // AssetBundle 不会被干掉
                if (IsNativeObjectAlive(replaceFont))
                {
                    return replaceFont;
                }
                else
                {
                    UnityResolve::Invoke<void>("il2cpp_gchandle_free", std::exchange(ReplaceFontHandle, nullptr));
                }
            }

            const auto extraAssetBundle = UnityResolve::Invoke<void*>("il2cpp_gchandle_get_target", bundleHandle);
            static auto AssetBundle_LoadAsset = Il2cppUtils::GetMethod(
                "UnityEngine.AssetBundleModule.dll",
                "UnityEngine",
                "AssetBundle",
                "LoadAsset_Internal",
                { "System.String", "System.Type" }
            );

            replaceFont = AssetBundle_LoadAsset->Invoke<void*>(extraAssetBundle, Il2cppString::New(fontPath), Font_Type);
            if (replaceFont)
            {
                ReplaceFontHandle = UnityResolve::Invoke<Il2CppGCHandle>("il2cpp_gchandle_new", replaceFont, false);
            }
            else
            {
                Log::Error("Cannot load asset font\n");
            }
        }
        else
        {
            Log::Error("Cannot find asset font\n");
        }
        return replaceFont;
    }
#else
    void* fontCache = nullptr;
    bool CreateFontFromPath(void* font, const std::filesystem::path& fontName) {
        if (!font) {
            return false;
        }

        const auto fontPath = Il2cppString::New(LocalifyData::EnginePath(fontName));
        if (!fontPath) {
            Log::Error("CreateFontFromPath failed: cannot create path string");
            return false;
        }

        static auto CreateFontFromPathIcall = reinterpret_cast<void (*)(void* self, Il2cppString* path)>(
                Il2cppUtils::il2cpp_resolve_icall("UnityEngine.Font::Internal_CreateFontFromPath(UnityEngine.Font,System.String)")
        );
        if (CreateFontFromPathIcall) {
            CreateFontFromPathIcall(font, fontPath);
            return true;
        }

        static auto CreateFontFromPathMethod = [] {
            auto method = Il2cppUtils::GetMethod(
                    "UnityEngine.TextRenderingModule.dll",
                    "UnityEngine",
                    "Font",
                    "Internal_CreateFontFromPath",
                    { "UnityEngine.Font", "System.String" }
            );
            if (method) {
                return method;
            }

            return Il2cppUtils::GetMethod(
                    "UnityEngine.TextRenderingModule.dll",
                    "UnityEngine",
                    "Font",
                    "Internal_CreateFontFromPath"
            );
        }();
        if (!CreateFontFromPathMethod || !CreateFontFromPathMethod->function || !CreateFontFromPathMethod->address) {
            Log::Error("CreateFontFromPath failed: method not found");
            return false;
        }

        using CreateFontFromPathManagedFn = void (*)(void* font, Il2cppString* path, void* method);
        const auto createFontFromPath = reinterpret_cast<CreateFontFromPathManagedFn>(
                CreateFontFromPathMethod->function
        );
        createFontFromPath(font, fontPath, CreateFontFromPathMethod->address);
        return true;
    }

    void* GetReplaceFont() {
        return LocalifyData::ReadOrFallback<void*>(nullptr, [&]() -> void* {
        const auto fontName = LocalifyData::Find("local-files/gkamsZHFontMIX.otf");
        if (fontName.empty()) return nullptr;
        static std::filesystem::path cachedFontPath;
        static std::filesystem::file_time_type cachedFontTime{};
        const auto fontTime = std::filesystem::last_write_time(fontName);
        if (!std::filesystem::exists(fontName)) {
            return nullptr;
        }

        static auto Font_klass = Il2cppUtils::GetClass("UnityEngine.TextRenderingModule.dll",
                                                       "UnityEngine", "Font");
        static auto Font_ctor = Il2cppUtils::GetMethod("UnityEngine.TextRenderingModule.dll",
                                                       "UnityEngine", "Font", ".ctor");
        if (!Font_klass || !Font_ctor) {
            Log::Error("GetReplaceFont failed: Font class or constructor not found");
            return nullptr;
        }

        if (fontCache) {
            if (cachedFontPath == fontName && cachedFontTime == fontTime && IsNativeObjectAlive(fontCache)) {
                return fontCache;
            }
        }

        const auto newFont = Font_klass->New<void*>();
        if (!newFont) {
            Log::Error("GetReplaceFont failed: cannot create Font instance");
            return nullptr;
        }
        Font_ctor->Invoke<void>(newFont);

        if (!CreateFontFromPath(newFont, fontName)) {
            return nullptr;
        }

        fontCache = newFont;
        cachedFontPath = fontName; cachedFontTime = fontTime;
        return newFont;

        }, [](const char* error) {
            static std::atomic<unsigned> reports{};
            if (reports.fetch_add(1) < 8) Log::ErrorFmt("Font path refused; native font retained: %s", error);
        });
    }
#endif

    // A managed object address can be reused after the original object is collected, and the
    // replacement Font is dropped by Resources.UnloadUnusedAssets on scene loads. Pair the address
    // with both InstanceIDs so a recycled address or a reloaded Font is set up again - and so the
    // map is never cleared wholesale, which would re-initialize every live asset and reshuffle the
    // atlas under text that is already on screen.
    struct UpdatedFontState {
        int fontAssetInstanceId;
        int sourceFontInstanceId;
    };
    std::unordered_map<void*, UpdatedFontState> updatedFontStates{};
    void UpdateFont(void* TMP_Textself) {
        if (!Config::replaceFont) return;
        static auto get_font = Il2cppUtils::GetMethod("Unity.TextMeshPro.dll",
                                                      "TMPro", "TMP_Text", "get_font");
        static auto set_font = Il2cppUtils::GetMethod("Unity.TextMeshPro.dll",
                                                      "TMPro", "TMP_Text", "set_font");
        static auto get_name = Il2cppUtils::GetMethod("UnityEngine.CoreModule.dll",
                                                      "UnityEngine", "Object", "get_name");
//        static auto set_fontMaterial = Il2cppUtils::GetMethod("Unity.TextMeshPro.dll",
//                                                      "TMPro", "TMP_Text", "set_fontMaterial");
//        static auto ForceMeshUpdate = Il2cppUtils::GetMethod("Unity.TextMeshPro.dll",
//                                                      "TMPro", "TMP_Text", "ForceMeshUpdate");
//
//        static auto get_material = Il2cppUtils::GetMethod("Unity.TextMeshPro.dll",
//                                                      "TMPro", "TMP_Asset", "get_material");

        static auto set_sourceFontFile = Il2cppUtils::GetMethod("Unity.TextMeshPro.dll", "TMPro",
                                                                "TMP_FontAsset", "set_sourceFontFile");
        static auto set_atlasPopulationMode = Il2cppUtils::GetMethod(
                "Unity.TextMeshPro.dll", "TMPro", "TMP_FontAsset", "set_atlasPopulationMode",
                { "TMPro.AtlasPopulationMode" });
        static auto set_isMultiAtlasTexturesEnabled = Il2cppUtils::GetMethod(
                "Unity.TextMeshPro.dll", "TMPro", "TMP_FontAsset", "set_isMultiAtlasTexturesEnabled",
                { "System.Boolean" });
        static auto ClearFontAssetData = Il2cppUtils::GetMethod(
                "Unity.TextMeshPro.dll", "TMPro", "TMP_FontAsset", "ClearFontAssetData",
                { "System.Boolean" });
        static auto get_atlasWidth = Il2cppUtils::GetMethod("Unity.TextMeshPro.dll", "TMPro",
                                                            "TMP_FontAsset", "get_atlasWidth");
        static auto set_atlasWidth = Il2cppUtils::GetMethod(
                "Unity.TextMeshPro.dll", "TMPro", "TMP_FontAsset", "set_atlasWidth",
                { "System.Int32" });
        static auto set_atlasHeight = Il2cppUtils::GetMethod(
                "Unity.TextMeshPro.dll", "TMPro", "TMP_FontAsset", "set_atlasHeight",
                { "System.Int32" });
        static auto get_atlasTextureCount = Il2cppUtils::GetMethod("Unity.TextMeshPro.dll", "TMPro",
                                                                   "TMP_FontAsset", "get_atlasTextureCount");
        static auto GetInstanceID = Il2cppUtils::GetMethod(
                "UnityEngine.CoreModule.dll", "UnityEngine", "Object", "GetInstanceID");
        // TMP's own "this font asset changed, re-layout everything using it" broadcast.
        static auto ON_FONT_PROPERTY_CHANGED = Il2cppUtils::GetMethod(
                "Unity.TextMeshPro.dll", "TMPro", "TMPro_EventManager", "ON_FONT_PROPERTY_CHANGED",
                { "System.Boolean", "UnityEngine.Object" });

        if (!get_font || !set_font || !get_name || !set_sourceFontFile || !set_atlasPopulationMode ||
            !set_isMultiAtlasTexturesEnabled || !ClearFontAssetData || !get_atlasWidth ||
            !set_atlasWidth || !set_atlasHeight || !get_atlasTextureCount || !GetInstanceID ||
            !ON_FONT_PROPERTY_CHANGED) {
            Log::Error("UpdateFont disabled: a TMP_FontAsset method could not be resolved");
            return;
        }

        auto fontAsset = get_font->Invoke<void*>(TMP_Textself);
        if (!fontAsset) {
            return;
        }

        // 检查字体名称，跳过 CampusAlphanumeric 系列字体
        auto fontAssetName = get_name->Invoke<Il2cppString*>(fontAsset);
        if (fontAssetName) {
            std::string fontName = fontAssetName->ToString();
            std::transform(fontName.begin(), fontName.end(), fontName.begin(),
                [](unsigned char c) { return std::tolower(c); });
            if (fontName.find("campusalphanumeric") != std::string::npos) {
                return;  // 保持原版数字字体
            }
        }

        auto newFont = GetReplaceFont();
        if (!newFont) return;

        const auto fontInstanceId = GetInstanceID->Invoke<int>(fontAsset);
        const auto sourceFontInstanceId = GetInstanceID->Invoke<int>(newFont);
        const auto known = updatedFontStates.find(fontAsset);
        const bool isNewAsset = known == updatedFontStates.end() ||
                                known->second.fontAssetInstanceId != fontInstanceId;
        const bool sourceFontReloaded = !isNewAsset &&
                                        known->second.sourceFontInstanceId != sourceFontInstanceId;
        if (isNewAsset || sourceFontReloaded) {
            // Mark the asset before rebuilding it: TMP can re-enter one of the text hooks below
            // while the rebuild is in progress.
            updatedFontStates.insert_or_assign(
                    fontAsset, UpdatedFontState{ fontInstanceId, sourceFontInstanceId });
            set_sourceFontFile->Invoke<void>(fontAsset, newFont);
        }
        // Only a genuinely new asset is rebuilt. Resources.UnloadUnusedAssets drops the replacement
        // Font on most scene loads, and re-clearing on every reload throws away glyphs that text
        // already on screen is still pointing at - it keeps its stale atlas coordinates and renders
        // the wrong characters, or nothing at all once the atlas is no longer refilled. The glyphs
        // already in the atlas came from an identical font file, so a reloaded Font can simply be
        // re-assigned without touching them.
        if (isNewAsset) {
            set_atlasPopulationMode->Invoke<void>(fontAsset, 1); // AtlasPopulationMode.Dynamic
            set_isMultiAtlasTexturesEnabled->Invoke<void>(fontAsset, true);

            // Glyphs that do not fit on atlas page 0 get a second material, which puts them in
            // textInfo.meshInfo[1]. The game's stylized text only submits meshInfo[0], so those
            // characters vanish - correct advance, no quad - while ordinary UI still draws them.
            // Measured from a frame capture: shelf pitch 79px, ~735 glyphs per 2048x2048 page, and
            // page 0 was completely full, so the spill was guaranteed rather than occasional.
            // 4096x4096 holds ~2900 glyphs (16MB of A8); 20 minutes of play reaches about a third.
            // ponytail: still a ceiling. The atlasTextureCount check below reports when it is hit;
            // the real fix is making the stylized text submit its sub meshes.
            if (get_atlasWidth->Invoke<int>(fontAsset) < 4096) {
                set_atlasWidth->Invoke<void>(fontAsset, 4096);
                set_atlasHeight->Invoke<void>(fontAsset, 4096);
            }
            // Clear, not UpdateFontAssetData: the latter re-adds the asset's entire original
            // character table first, spending page 0 on glyphs the translation never shows.
            ClearFontAssetData->Invoke<void>(fontAsset, false);
            // Clearing invalidates the atlas coordinates baked into every mesh already generated
            // from this asset. Without this broadcast those texts keep the stale coordinates: the
            // game's ruby text objects, laid out before the rebuild, showed wrong glyphs when the
            // old character table was re-added and nothing at all once it was not.
            ON_FONT_PROPERTY_CHANGED->Invoke<void>(true, fontAsset);
        }

        static int reportedAtlasPages = 1;
        const auto atlasPages = get_atlasTextureCount->Invoke<int>(fontAsset);
        if (atlasPages > reportedAtlasPages) {
            reportedAtlasPages = atlasPages;
            Log::ErrorFmt("Font atlas spilled to page %d on [%s] - stylized text will start "
                          "dropping characters",
                          atlasPages - 1, fontAssetName ? fontAssetName->ToString().c_str() : "?");
        }

        set_font->Invoke<void>(TMP_Textself, fontAsset);

//        auto fontMaterial = get_material->Invoke<void*>(fontAsset);
//        set_fontMaterial->Invoke<void>(TMP_Textself, fontMaterial);
//        ForceMeshUpdate->Invoke<void>(TMP_Textself, false, false);
    }

    DEFINE_HOOK(void, TMP_Text_PopulateTextBackingArray, (void* self, UnityResolve::UnityType::String* text, int start, int length)) {
        if (!text) {
            return TMP_Text_PopulateTextBackingArray_Orig(self, text, start, length);
        }

        static auto Substring = Il2cppUtils::GetMethod("mscorlib.dll", "System", "String", "Substring",
                                                       {"System.Int32", "System.Int32"});

        const std::string origText = Substring->Invoke<Il2cppString*>(text, start, length)->ToString();
        std::string transText;
        if (LookupTranslation(origText, &transText)) {
            const auto newText = UnityResolve::UnityType::String::New(transText);
            UpdateFont(self);
            return TMP_Text_PopulateTextBackingArray_Orig(self, newText, 0, newText->length);
        }

        if (Config::textTest) {
            TMP_Text_PopulateTextBackingArray_Orig(self, UnityResolve::UnityType::String::New("[TP]" + text->ToString()), start, length + 4);
        }
        else {
            TMP_Text_PopulateTextBackingArray_Orig(self, text, start, length);
        }
        UpdateFont(self);
    }

    DEFINE_HOOK(void, TMP_Text_set_text, (void* self, Il2cppString* value, void* mtd)) {
        if (!value) {
            return TMP_Text_set_text_Orig(self, value, mtd);
        }
        NoteTextSeen();
        const std::string origText = value->ToString();
        std::string transText;
        if (LookupTranslation(origText, &transText)) {
            NoteTextTranslated();
            const auto newText = UnityResolve::UnityType::String::New(transText);
            UpdateFont(self);
            return TMP_Text_set_text_Orig(self, newText, mtd);
        }
        if (Config::textTest) {
            TMP_Text_set_text_Orig(self, UnityResolve::UnityType::String::New("[TT]" + origText), mtd);
        }
        else {
            TMP_Text_set_text_Orig(self, value, mtd);
        }
        UpdateFont(self);
    }

    DEFINE_HOOK(void, TMP_Text_SetText_1, (void* self, Il2cppString* sourceText, void* mtd)) {
        if (!sourceText) {
            return TMP_Text_SetText_1_Orig(self, sourceText, mtd);
        }
        NoteTextSeen();
        const std::string origText = sourceText->ToString();
        std::string transText;
        if (LookupTranslation(origText, &transText)) {
            NoteTextTranslated();
            const auto newText = UnityResolve::UnityType::String::New(transText);
            UpdateFont(self);
            return TMP_Text_SetText_1_Orig(self, newText, mtd);
        }
        if (Config::textTest) {
            TMP_Text_SetText_1_Orig(self, UnityResolve::UnityType::String::New("[T1]" + origText), mtd);
        }
        else {
            TMP_Text_SetText_1_Orig(self, sourceText, mtd);
        }
        UpdateFont(self);
    }

    DEFINE_HOOK(void, TMP_Text_SetText_2, (void* self, Il2cppString* sourceText, bool syncTextInputBox, void* mtd)) {
		if (!sourceText) {
			return TMP_Text_SetText_2_Orig(self, sourceText, syncTextInputBox, mtd);
		}
		const std::string origText = sourceText->ToString();
		std::string transText;
		if (LookupTranslation(origText, &transText)) {
			const auto newText = UnityResolve::UnityType::String::New(transText);
			UpdateFont(self);
			return TMP_Text_SetText_2_Orig(self, newText, syncTextInputBox, mtd);
		}
		if (Config::textTest) {
			TMP_Text_SetText_2_Orig(self, UnityResolve::UnityType::String::New("[TS]" + sourceText->ToString()), syncTextInputBox, mtd);
		}
		else {
			TMP_Text_SetText_2_Orig(self, sourceText, syncTextInputBox, mtd);
		}
		UpdateFont(self);
    }

    DEFINE_HOOK(void, TextMeshProUGUI_Awake, (void* self, void* method)) {
        // Log::InfoFmt("TextMeshProUGUI_Awake at %p, self at %p", TextMeshProUGUI_Awake_Orig, self);

        const auto TMP_Text_klass = Il2cppUtils::GetClass("Unity.TextMeshPro.dll",
                                                                     "TMPro", "TMP_Text");
        const auto get_Text_method = TMP_Text_klass->Get<UnityResolve::Method>("get_text");
        const auto set_Text_method = TMP_Text_klass->Get<UnityResolve::Method>("set_text");
        const auto currText = get_Text_method->Invoke<UnityResolve::UnityType::String*>(self);
        if (currText) {
            //Log::InfoFmt("TextMeshProUGUI_Awake: %s", currText->ToString().c_str());
            NoteTextSeen();
            std::string transText;
            if (Local::GetGenericText(currText->ToString(), &transText)) {
                NoteTextTranslated();
                if (Config::textTest) {
                    set_Text_method->Invoke<void>(self, UnityResolve::UnityType::String::New("[TA]" + transText));
                }
                else {
                    set_Text_method->Invoke<void>(self, UnityResolve::UnityType::String::New(transText));
                }
            }
        }

        // set_font->Invoke<void>(self, font);
        UpdateFont(self);
        TextMeshProUGUI_Awake_Orig(self, method);
    }

    // Legacy UnityEngine.UI.Text hook（礼物/邮件等非TMP界面）
    DEFINE_HOOK(void, UIText_set_text, (void* self, Il2cppString* value)) {
        if (!value) {
            return UIText_set_text_Orig(self, value);
        }
        const std::string origText = value->ToString();
        std::string transText;
        if (LookupTranslation(origText, &transText)) {
            const auto newText = UnityResolve::UnityType::String::New(transText);
            return UIText_set_text_Orig(self, newText);
        }
        if (Config::textTest) {
            UIText_set_text_Orig(self, UnityResolve::UnityType::String::New("[UI]" + origText));
        }
        else {
            UIText_set_text_Orig(self, value);
        }
    }

    // TMP_Text.SetCharArray(char[], int, int) — 礼物/邮件描述文字通过此路径设置
    DEFINE_HOOK(void, TMP_Text_SetCharArray, (void* self, void* charArray, int start, int count, void* mtd)) {
        if (charArray && start >= 0 && count > 0) {
            // IL2CPP char[] elements are uint16_t (UTF-16)
            auto arr = reinterpret_cast<UnityResolve::UnityType::Array<uint16_t>*>(charArray);
            // 边界检查：确保 start+count 不超出数组长度
            if (static_cast<uintptr_t>(start + count) <= arr->max_length) {
                auto rawData = arr->GetData();
                if (rawData) {
                    // rawData 是 uintptr_t（字节地址），每个 char16_t 占 2 字节
                    // 必须用 start * sizeof(char16_t) 而非直接 + start（否则偏移量减半）
                    const std::u16string u16(
                        reinterpret_cast<const char16_t*>(rawData + static_cast<uintptr_t>(start) * sizeof(char16_t)),
                        static_cast<size_t>(count));
                    const std::string origText = Misc::ToUTF8(u16);
                    std::string transText;
                    if (LookupTranslation(origText, &transText)) {
                        NoteTextSeen();
                        NoteTextTranslated();
                        UpdateFont(self);
                        TMP_Text_set_text_Orig(self, Il2cppString::New(transText), nullptr);
                        return;
                    }
                    if (Config::textTest) {
                        UpdateFont(self);
                        TMP_Text_set_text_Orig(self, Il2cppString::New("[CA]" + origText), nullptr);
                        return;
                    }
                }
            }
        }
        TMP_Text_SetCharArray_Orig(self, charArray, start, count, mtd);
    }

    // Text written before the snapshot existed keeps its Japanese string: the
    // game stores the string, not the key, so no later lookup can repair it.
    // Publication therefore sweeps every live label once; the same path serves
    // "Reload Config And Translation Data".
    namespace {
        // Labels arrive with newlines and trailing spaces; one log line per
        // label stays greppable.
        std::string OneLine(const std::string& text, size_t limit = 96) {
            std::string out;
            for (size_t i = 0; i < text.size() && out.size() < limit; ++i) {
                const char c = text[i];
                out.push_back((c == '\n' || c == '\r' || c == '\t') ? ' ' : c);
            }
            if (text.size() > limit) out += "...";
            return out;
        }
    }

    void RetranslateAllTexts(const char* reason) {
        using TextArray = UnityResolve::UnityType::Array<void*>;
        auto* textClass = Il2cppUtils::GetClass("Unity.TextMeshPro.dll", "TMPro", "TMP_Text");
        if (!textClass) {
            Log::ErrorFmt("RetranslateAllTexts(%s): TMP_Text class not resolvable", reason);
            return;
        }
        auto* findObjects = Il2cppUtils::GetMethod("UnityEngine.CoreModule.dll", "UnityEngine",
                                                   "Object", "FindObjectsOfType",
                                                   {"System.Type", "System.Boolean"});
        auto* getTextMethod = textClass->Get<UnityResolve::Method>("get_text");
        auto* setTextMethod = textClass->Get<UnityResolve::Method>("set_text");
        auto* type = static_cast<void*>(textClass->GetType());
        if (!findObjects || !getTextMethod || !setTextMethod || !type) {
            Log::ErrorFmt("RetranslateAllTexts(%s): TMP_Text accessors unavailable", reason);
            return;
        }
        // Called through the resolved entry point, not il2cpp_runtime_invoke:
        // that export returns reference values as the object pointer, and the
        // UnityResolve wrapper dereferences them one level too deep. The
        // trailing MethodInfo travels with the call, exactly like the detours
        // that share this signature.
        auto* find = findObjects->Cast<TextArray*, void*, bool, void*>();
        auto* getText = getTextMethod->Cast<Il2cppString*, void*>();
        auto* setText = setTextMethod->Cast<void, void*, Il2cppString*, void*>();
        if (!find || !getText || !setText) {
            Log::ErrorFmt("RetranslateAllTexts(%s): entry points unavailable", reason);
            return;
        }
        auto* texts = find(type, false, findObjects->address);
        if (!texts) {
            Log::ErrorFmt("RetranslateAllTexts(%s): FindObjectsOfType returned null", reason);
            return;
        }
        // A wrong array header reads as an enormous length instead of a fault,
        // so refuse implausible results before walking them.
        if (texts->max_length == 0) {
            Log::InfoFmt("Retranslated 0 live TMP texts after %s (nothing on screen yet)", reason);
            return;
        }
        if (texts->max_length > 100000) {
            Log::ErrorFmt("RetranslateAllTexts(%s): implausible array length %zu; sweep skipped",
                          reason, static_cast<size_t>(texts->max_length));
            return;
        }
        // The labels belong to the scene; the result array does not, so it is
        // rooted for the walk.
        const auto handle = UnityResolve::Invoke<Il2CppGCHandle>("il2cpp_gchandle_new", texts, false);
        const auto started = std::chrono::steady_clock::now();
        static std::atomic_bool sampleDone{false};
        const bool dumpAll = !sampleDone.exchange(true);
        size_t visited = 0;
        size_t applied = 0;
        for (uintptr_t index = 0; index < texts->max_length; ++index) {
            auto* text = texts->At(static_cast<unsigned int>(index));
            if (!text) continue;
            ++visited;
            auto* current = getText(text);
            if (!current) continue;
            const auto source = current->ToString();
            std::string translated;
            const bool hit = LookupTranslation(source, &translated);
            // First sweep dumps every label; later sweeps log their first hits,
            // which shows whether the same labels keep reverting to the source.
            const bool logThis = (dumpAll && visited <= 60) || (!dumpAll && hit && applied < 3);
            if (logThis) {
                const auto* obj = static_cast<const Il2cppUtils::Il2CppObject*>(text);
                const auto* klass = obj && obj->klass
                    ? static_cast<const Il2cppUtils::Il2CppClassHead*>(obj->klass) : nullptr;
                Log::InfoFmt("[sweep] #%zu %s::%s hit=%d \"%s\" -> \"%s\"", visited - 1,
                             klass ? klass->namespaze : "?", klass ? klass->name : "?",
                             hit ? 1 : 0, OneLine(source).c_str(), OneLine(translated).c_str());
            }
            if (!hit) continue;
            // Route through the detour so font replacement and textTest stay in
            // a single place.
            setText(text, current, nullptr);
            ++applied;
        }
        if (handle) UnityResolve::Invoke<void>("il2cpp_gchandle_free", handle);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started).count();
        Log::InfoFmt("Retranslated %zu of %zu live TMP texts after %s in %lld ms",
                     applied, visited, reason, static_cast<long long>(elapsed));
    }

    namespace {
        long long NowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        // Offsets from publication. The title UI is built in the same frame
        // batch that carries the first snapshot, and further panels follow, so
        // a single sweep cannot cover them.
        constexpr long long kSweepOffsetsMs[] = {250, 1000, 2500, 6000, 12000, 20000};
        constexpr size_t kSweepCount = sizeof(kSweepOffsetsMs) / sizeof(kSweepOffsetsMs[0]);
        std::atomic<int> g_sweepGeneration{0};
        std::atomic<long long> g_sweepArmMs{0};
        int g_sweepActiveGen = 0;   // main thread only
        int g_sweepDoneGen = 0;     // main thread only
        size_t g_sweepStep = 0;     // main thread only
        int g_sweepsRun = 0;        // main thread only
    }

    void ScheduleRetranslateSweeps() {
        g_sweepArmMs.store(NowMs(), std::memory_order_relaxed);
        g_sweepGeneration.fetch_add(1, std::memory_order_release);
    }

    void TickRetranslateSweeps() {
        const int generation = g_sweepGeneration.load(std::memory_order_acquire);
        if (generation == g_sweepDoneGen) return;
        if (generation != g_sweepActiveGen) {
            g_sweepActiveGen = generation;
            g_sweepStep = 0;
        }
        const auto elapsed = NowMs() - g_sweepArmMs.load(std::memory_order_relaxed);
        // At most one sweep per frame: a sweep walks the whole scene.
        if (g_sweepStep < kSweepCount && elapsed >= kSweepOffsetsMs[g_sweepStep]) {
            ++g_sweepStep;
            ++g_sweepsRun;
            RetranslateAllTexts("scheduled sweep");
        }
        if (g_sweepStep >= kSweepCount) {
            g_sweepDoneGen = generation;
            Log::InfoFmt("%d scheduled retranslation sweeps finished %lld ms after publication",
                         g_sweepsRun, static_cast<long long>(elapsed));
            g_sweepsRun = 0;
        }
    }

    void TextDetourStats(unsigned long long* seen, unsigned long long* translated,
                         unsigned long long* i18nSeen, unsigned long long* i18nTranslated) {
        if (seen) *seen = g_textDetoursSeen.load(std::memory_order_relaxed);
        if (translated) *translated = g_textDetoursTranslated.load(std::memory_order_relaxed);
        if (i18nSeen) *i18nSeen = g_i18nDetoursSeen.load(std::memory_order_relaxed);
        if (i18nTranslated) *i18nTranslated = g_i18nDetoursTranslated.load(std::memory_order_relaxed);
    }

    DEFINE_HOOK(void, TextField_set_value, (void* self, Il2cppString* value)) {
        if (value) {
            std::string transText;
            if (LookupTranslation(value->ToString(), &transText)) {
                return TextField_set_value_Orig(self, UnityResolve::UnityType::String::New(transText));
            }
        }
        TextField_set_value_Orig(self, value);
    }

    // 未使用的 Hook
    DEFINE_HOOK(void, EffectGroup_ctor, (void* self, void* mtd)) {
        // auto self_klass = Il2cppUtils::get_class_from_instance(self);
        // Log::DebugFmt("EffectGroup_ctor: self: %s::%s", self_klass->namespaze, self_klass->name);
        EffectGroup_ctor_Orig(self, mtd);
    }

    // 原样返回传入的 ProduceStepType，阻止 SP 被转换成 Normal，日程上才看得到 SP。
    // 不能调 _Orig，调了就是原版行为，SP 会被抹平。
    DEFINE_HOOK(int, ExamExtensions_ExchangeSpToNormal, (int type, void* mtd)) {
        return Config::dbgMode ? type : ExamExtensions_ExchangeSpToNormal_Orig(type, mtd);
    }

#ifdef GKMS_WINDOWS
    std::atomic_bool dmmAuthenticated{false};

    DEFINE_HOOK(void, AuthLoginRequest_ctor, (void* self, void* mtd)) {
        dmmAuthenticated.store(false);
        AuthLoginRequest_ctor_Orig(self, mtd);
    }
#endif

    // 用于本地化 MasterDB
    DEFINE_HOOK(void, MessageExtensions_MergeFrom, (void* message, Il2cppUtils::ReadOnlySpanByte span, bool discardUnknownFields, void* registry, void* mtd)) {
        MessageExtensions_MergeFrom_Orig(message, span, discardUnknownFields, registry, mtd);
        if (message) {
            auto ret_klass = Il2cppUtils::get_class_from_instance(message);
            if (ret_klass) {
#ifdef GKMS_WINDOWS
                if (std::string_view(ret_klass->name) == "AuthLoginResponse" &&
                    std::string_view(ret_klass->namespaze) == "Campus.Common.Proto.Client.Api") {
                    static const auto getGameAuthToken = Il2cppUtils::il2cpp_class_get_method_from_name(
                        ret_klass, "get_GameAuthToken", 0);
                    if (getGameAuthToken && getGameAuthToken->methodPointer) {
                        const auto getter = reinterpret_cast<Il2cppString* (*)(void*, const void*)>(
                            getGameAuthToken->methodPointer);
                        const auto token = getter(message, getGameAuthToken);
                        dmmAuthenticated.store(token && token->length > 0);
                    }
                }
#endif
                // Log::DebugFmt("LocalizeMasterItem: %s", ret_klass->name);
                MasterLocal::LocalizeMasterItem(message, ret_klass->name);
            }
        }
    }

    /*
    // 未使用的 Hook
    DEFINE_HOOK(void, MasterBase_GetAll, (void* self, UnityResolve::UnityType::Array<UnityResolve::UnityType::Byte>* getAllSQL,
            int sqlLength, UnityResolve::UnityType::List<void*>* result, void* predicate, void* comparison, void* mtd)) {
        // result: List<Campus.Common.Proto.Client.Master.*>, 和 query 的表名一致

        MasterBase_GetAll_Orig(self, getAllSQL, sqlLength, result, predicate, comparison, mtd);

        auto data_ptr = reinterpret_cast<std::uint8_t*>(getAllSQL->GetData());
        std::string qS(data_ptr, data_ptr + sqlLength);


        Il2cppUtils::Tools::CSListEditor resultList(result);
        MasterLocal::LocalizeMaster(qS, result);
    }

    void LocalizeFindByKey(void* result, void* self) {
        return;  // 暂时不需要了
        auto self_klass = Il2cppUtils::get_class_from_instance(self);
        Log::DebugFmt("Localize: %s", self_klass->name);  // FeatureLockMaster
        // return;

        if (!result) return;
        auto result_klass = Il2cppUtils::get_class_from_instance(result);
        std::string klassName = result_klass->name;

        auto MasterBase_klass = Il2cppUtils::get_class_from_instance(self);
        auto MasterBase_GetTableName = Il2cppUtils::il2cpp_class_get_method_from_name(MasterBase_klass, "GetTableName", 0);
        if (MasterBase_GetTableName) {
            auto tableName = reinterpret_cast<Il2cppString* (*)(void*, void*)>(MasterBase_GetTableName->methodPointer)(self, MasterBase_GetTableName);
            // Log::DebugFmt("MasterBase_FindByKey: %s", tableName->ToString().c_str());

            if (klassName == "List`1") {
                MasterLocal::LocalizeMaster(result, tableName->ToString());
            }
            else {
                MasterLocal::LocalizeMasterItem(result, tableName->ToString());
            }
        }
    }*/

    DEFINE_HOOK(Il2cppString*, OctoCaching_GetResourceFileName, (void* data, void* method)) {
        auto ret = OctoCaching_GetResourceFileName_Orig(data, method);
        //Log::DebugFmt("OctoCaching_GetResourceFileName: %s", ret->ToString().c_str());
        return ret;
    }

    DEFINE_HOOK(void, OctoResourceLoader_LoadFromCacheOrDownload,
                (void* self, Il2cppString* resourceName, void* onComplete, void* onProgress, void* method)) {

        Log::DebugFmt("OctoResourceLoader_LoadFromCacheOrDownload: %s\n", resourceName->ToString().c_str());

        std::string replaceStr;
        if (Local::GetResourceText(resourceName->ToString(), &replaceStr)) {
            const auto onComplete_klass = Il2cppUtils::get_class_from_instance(onComplete);
            const auto onComplete_invoke_mtd = UnityResolve::Invoke<Il2cppUtils::MethodInfo*>(
                    "il2cpp_class_get_method_from_name", onComplete_klass, "Invoke", 2);
            if (onComplete_invoke_mtd) {
                const auto onComplete_invoke = reinterpret_cast<void (*)(void*, Il2cppString*, void*)>(
                        onComplete_invoke_mtd->methodPointer
                );
                onComplete_invoke(onComplete, UnityResolve::UnityType::String::New(replaceStr), nullptr);
                return;
            }
        }

        return OctoResourceLoader_LoadFromCacheOrDownload_Orig(self, resourceName, onComplete, onProgress, method);
    }

    DEFINE_HOOK(void, OnDownloadProgress_Invoke, (void* self, Il2cppString* name, uint64_t receivedLength, uint64_t contentLength)) {
        Log::DebugFmt("OnDownloadProgress_Invoke: %s, %lu/%lu", name->ToString().c_str(), receivedLength, contentLength);
        OnDownloadProgress_Invoke_Orig(self, name, receivedLength, contentLength);
    }

    // UnHooked
    DEFINE_HOOK(UnityResolve::UnityType::String*, UI_I18n_GetOrDefault, (void* self,
            UnityResolve::UnityType::String* key, UnityResolve::UnityType::String* defaultKey, void* method)) {

        auto ret = UI_I18n_GetOrDefault_Orig(self, key, defaultKey, method);

        // Log::DebugFmt("UI_I18n_GetOrDefault: key: %s, default: %s, result: %s", key->ToString().c_str(), defaultKey->ToString().c_str(), ret->ToString().c_str());

        return ret;
        // return UnityResolve::UnityType::String::New("[I18]" + ret->ToString());
    }

    /*
    DEFINE_HOOK(void*, UserDataManagerBase_get__userIdolCardSkinList, (void* self, void* mtd)) {  // Live默认选择
        auto ret = UserDataManagerBase_get__userIdolCardSkinList_Orig(self, mtd);
        Log::DebugFmt("UserDataManagerBase_get__userIdolCardSkinList: %p", ret);
        return ret;
    }
    DEFINE_HOOK(void*, UserDataManagerBase_get__userCostumeList, (void* self, void* mtd)) {  // 服装选择界面
        auto ret = UserDataManagerBase_get__userCostumeList_Orig(self, mtd);
        Log::DebugFmt("UserDataManagerBase_get__userCostumeList: %p", ret);
        return ret;
    }
    DEFINE_HOOK(void*, UserDataManagerBase_get__userCostumeHeadList, (void* self, void* mtd)) {  // 服装选择界面
        auto ret = UserDataManagerBase_get__userCostumeHeadList_Orig(self, mtd);
        Log::DebugFmt("UserDataManagerBase_get__userCostumeHeadList: %p", ret);
        return ret;
    }*/

    // 名片编辑页的 P 偶像页签用 UserIdolCardSkinList.Exists(skin.Id) 过滤“拥有的皮肤”，随后按底卡去
    // UserIdolCardList 查 UserIdolCard 取 IllustrationStage。下面 Exists 对所有 i_card-skin-* 返回 true 会把
    // 没有底卡的皮肤也放进去，查到 null 直接 NRE，整个界面初始化中断（表现为卡死）。该模型构造期间放行真实结果。
    static bool meishiModelConstructing = false;
    DEFINE_HOOK(void, MeishiBasePIdolTabPageModel_ctor, (void* self, void* mtd)) {
        meishiModelConstructing = true;
        MeishiBasePIdolTabPageModel_ctor_Orig(self, mtd);
        meishiModelConstructing = false;
    }

    DEFINE_HOOK(bool, UserIdolCardSkinCollection_Exists, (void* self, Il2cppString* id, void* mtd)) { // Live默认选择
        auto ret = UserIdolCardSkinCollection_Exists_Orig(self, id, mtd);
        // Log::DebugFmt("UserIdolCardSkinCollection_Exists: %s, ret: %d", id->ToString().c_str(), ret);
        if (!(Config::dbgMode && Config::unlockAllLive)) return ret;
        if (meishiModelConstructing) return ret;

        if (id) {
            std::string idStr = id->ToString();
            if (idStr.starts_with("music") || idStr.starts_with("i_card-skin")) {  // eg. music-all-kllj-006, i_card-skin-hski-3-002
                return true;
            }
        }
        return ret;
    }

    void* GetMethodPointerByArgCount(const std::string& assemblyName, const std::string& nameSpaceName,
                                     const std::string& className, const std::string& methodName,
                                     size_t argsCount) {
        auto klass = Il2cppUtils::GetClass(assemblyName, nameSpaceName, className);
        if (!klass) return nullptr;

        for (auto method : klass->methods) {
            if (method && method->name == methodName && method->args.size() == argsCount) {
                return method->function;
            }
        }

        Log::ErrorFmt("GetMethodPointerByArgCount error: method %s::%s.%s with %zu args not found.",
                      nameSpaceName.c_str(), className.c_str(), methodName.c_str(), argsCount);
        return nullptr;
    }

#ifdef GKMS_WINDOWS
    DEFINE_HOOK(void, PictureBookLiveThumbnailView_SetReleaseDataAsync, (void* retstr, void* self, void* liveData, Il2cppString* characterId, bool isUnlocked, bool isNew, bool hasLiveSkin, void* ct, void* mtd)) {
        if (Config::dbgMode && Config::unlockAllLive) {
            isUnlocked = true;
            hasLiveSkin = true;
        }
        PictureBookLiveThumbnailView_SetReleaseDataAsync_Orig(retstr, self, liveData, characterId, isUnlocked, isNew, hasLiveSkin, ct, mtd);
    }

    DEFINE_HOOK(void, PictureBookLiveThumbnailView_SetUnReleaseDataAsync, (void* retstr, void* self, void* liveData, bool isExemptLive, Il2cppString* characterId, void* ct, void* mtd)) {
        if (Config::dbgMode && Config::unlockAllLive) {
            isExemptLive = true;
        }
        PictureBookLiveThumbnailView_SetUnReleaseDataAsync_Orig(retstr, self, liveData, isExemptLive, characterId, ct, mtd);
    }

    DEFINE_HOOK(void, PictureBookLiveThumbnailView_SetDataAsync, (void* retstr, void* self, void* liveData, Il2cppString* characterId, bool isReleased, bool isUnlocked, bool isNew, bool hasLiveSkin, void* ct, void* mtd)) {
        // Log::DebugFmt("PictureBookLiveThumbnailView_SetDataAsync: isReleased: %d, isUnlocked: %d, isNew: %d, hasLiveSkin: %d", isReleased, isUnlocked, isNew, hasLiveSkin);
        if (Config::dbgMode && Config::unlockAllLive) {
            isUnlocked = true;
            isReleased = true;
            hasLiveSkin = true;
        }
        PictureBookLiveThumbnailView_SetDataAsync_Orig(retstr, self, liveData, characterId, isReleased, isUnlocked, isNew, hasLiveSkin, ct, mtd);
    }
#else
    DEFINE_HOOK(void, PictureBookLiveThumbnailView_SetReleaseDataAsync, (void* self, void* liveData, Il2cppString* characterId, bool isUnlocked, bool isNew, bool hasLiveSkin, void* ct, void* mtd)) {
        if (Config::dbgMode && Config::unlockAllLive) {
            isUnlocked = true;
            hasLiveSkin = true;
        }
        PictureBookLiveThumbnailView_SetReleaseDataAsync_Orig(self, liveData, characterId, isUnlocked, isNew, hasLiveSkin, ct, mtd);
    }

    DEFINE_HOOK(void, PictureBookLiveThumbnailView_SetUnReleaseDataAsync, (void* self, void* liveData, bool isExemptLive, Il2cppString* characterId, void* ct, void* mtd)) {
        if (Config::dbgMode && Config::unlockAllLive) {
            isExemptLive = true;
        }
        PictureBookLiveThumbnailView_SetUnReleaseDataAsync_Orig(self, liveData, isExemptLive, characterId, ct, mtd);
    }

    DEFINE_HOOK(void, PictureBookLiveThumbnailView_SetDataAsync, (void* self, void* liveData, Il2cppString* characterId, bool isReleased, bool isUnlocked, bool isNew, bool hasLiveSkin, void* ct, void* mtd)) {
        // Log::DebugFmt("PictureBookLiveThumbnailView_SetDataAsync: isReleased: %d, isUnlocked: %d, isNew: %d, hasLiveSkin: %d", isReleased, isUnlocked, isNew, hasLiveSkin);
        if (Config::dbgMode && Config::unlockAllLive) {
            isUnlocked = true;
            isReleased = true;
            hasLiveSkin = true;
        }
        PictureBookLiveThumbnailView_SetDataAsync_Orig(self, liveData, characterId, isReleased, isUnlocked, isNew, hasLiveSkin, ct, mtd);
    }
#endif

    enum class GetIdolIdType {
        MusicId,
        CostumeId,
        CostumeHeadId
    };

    std::vector<std::string> GetIdolMusicIdAll(const std::string& charaNameId = "", GetIdolIdType getType = GetIdolIdType::MusicId) {
        // 传入例: fktn
        // System.Collections.Generic.List`1<valuetype [mscorlib]System.ValueTuple`2<class Campus.Common.Proto.Client.Master.IdolCardSkin, class Campus.Common.Proto.Client.Master.Music>>
        static auto get_IdolCardSkinMaster = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Master", "MasterManager", "get_IdolCardSkinMaster");
        static auto Master_GetAllWithSortByKey = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Master", "IdolCardSkinMaster", "GetAllWithSortByKey");
        static auto IdolCardSkin_get_Id = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "get_Id");
        static auto IdolCardSkin_get_IdolCardId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "get_IdolCardId");
        static auto IdolCardSkin_GetMusic = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "GetMusic");
        static auto IdolCardSkin_get_MusicId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "get_MusicId");
        static auto IdolCardSkin_get_CostumeId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "get_CostumeId");
        static auto IdolCardSkin_get_CostumeHeadId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "get_CostumeHeadId");
        static auto GetLiveMusics = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.OutGame",
                                                           "PictureBookWindowPresenter", "GetLiveMusics");

        auto idolCardSkinMaster = get_IdolCardSkinMaster->Invoke<void*>(nullptr);  // IdolCardSkinMaster

        std::vector<std::string> ret{};

        if (!idolCardSkinMaster) {
            Log::ErrorFmt("get_IdolCardSkinMaster failed: %p", idolCardSkinMaster);
            return ret;
        }
        // List<IdolCardSkin>
        auto idolCardSkinList = Master_GetAllWithSortByKey->Invoke<UnityResolve::UnityType::List<void*>*>(idolCardSkinMaster, 0x0, nullptr);

        auto idolCardSkins = idolCardSkinList->ToArray()->ToVector();
        const auto checkStartCharaId = "i_card-" + charaNameId;
        // Log::DebugFmt("checkStartCharaId: %s", checkStartCharaId.c_str());

        // origMusics->Clear();
        UnityResolve::Method* idGetFunc = nullptr;
        switch (getType) {
            case GetIdolIdType::MusicId: idGetFunc = IdolCardSkin_get_MusicId;
                break;
            case GetIdolIdType::CostumeId: idGetFunc = IdolCardSkin_get_CostumeId;
                break;
            case GetIdolIdType::CostumeHeadId: idGetFunc = IdolCardSkin_get_CostumeHeadId;
                break;
            default:
                idGetFunc = IdolCardSkin_get_MusicId;
        }

        for (auto i : idolCardSkins) {
            if (!i) continue;
            // auto charaId = IdolCardSkin_get_Id->Invoke<Il2cppString*>(i);
            auto targetId = idGetFunc->Invoke<Il2cppString*>(i);
            auto cardId = IdolCardSkin_get_IdolCardId->Invoke<Il2cppString*>(i)->ToString();
            auto music = IdolCardSkin_GetMusic->Invoke<void*>(i);

            if (charaNameId.empty() || cardId.starts_with(checkStartCharaId)) {
                std::string musicIdStr = targetId->ToString();
                // Log::DebugFmt("Add cardId: %s, musicId: %s", cardId.c_str(), musicIdStr.c_str());
                if (std::find(ret.begin(), ret.end(), musicIdStr) == ret.end()) {
                    ret.emplace_back(musicIdStr);
                }
            }
        }
        return ret;
    }

    void* AddIdsToUserDataCollectionFromMaster(void* origList, std::vector<std::string>& allIds,
                                               UnityResolve::Method* get_CostumeId, UnityResolve::Method* set_CostumeId, UnityResolve::Method* Clone) {
        std::unordered_set<std::string> existIds{};
        Il2cppUtils::Tools::CSListEditor listEditor(origList);
        if (listEditor.get_Count() <= 0) {
            return origList;
        }

        for (auto i : listEditor) {
            auto costumeId = get_CostumeId->Invoke<Il2cppString*>(i);
            if (!costumeId) continue;
            existIds.emplace(costumeId->ToString());
        }

        for (auto& i : allIds) {
            if (i.empty()) continue;
            // Log::DebugFmt("Try add %s", i.c_str());
            if (existIds.contains(i)) continue;

            auto userCostume = Clone->Invoke<void*>(listEditor.get_Item(0));
            set_CostumeId->Invoke<void>(userCostume, Il2cppString::New(i));
            listEditor.Add(userCostume);
        }
        return origList;
    }

    // 把主表全部服装/头部 ID 补进用户服装列表；klassName 决定按 body 还是 head 处理
    void* AugmentUserCostumeList(const std::string& klassName, void* origList) {
        if (klassName == "UserCostumeHeadCollection") {
            static auto UserCostume_Clone = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostumeHead", "Clone");
            static auto UserCostume_get_CostumeHeadId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostumeHead", "get_CostumeHeadId");
            static auto UserCostume_set_CostumeHeadId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostumeHead", "set_CostumeHeadId");

            // 游戏改名/改版本时这些会是 null，直接返回原列表，别带着空指针往下走
            if (!UserCostume_Clone || !UserCostume_get_CostumeHeadId || !UserCostume_set_CostumeHeadId) return origList;

            auto allIds = GetIdolMusicIdAll("", GetIdolIdType::CostumeHeadId);

            // List<Campus.Common.Proto.Client.Transaction.UserCostumeHead>
            return AddIdsToUserDataCollectionFromMaster(origList, allIds, UserCostume_get_CostumeHeadId, UserCostume_set_CostumeHeadId, UserCostume_Clone);
        }
        if (klassName == "UserCostumeCollection") {
            static auto UserCostume_Clone = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostume", "Clone");
            static auto UserCostume_get_CostumeId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostume", "get_CostumeId");
            static auto UserCostume_set_CostumeId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostume", "set_CostumeId");

            if (!UserCostume_Clone || !UserCostume_get_CostumeId || !UserCostume_set_CostumeId) return origList;

            auto allIds = GetIdolMusicIdAll("", GetIdolIdType::CostumeId);

            // List<Campus.Common.Proto.Client.Transaction.UserCostume>
            return AddIdsToUserDataCollectionFromMaster(origList, allIds, UserCostume_get_CostumeId, UserCostume_set_CostumeId, UserCostume_Clone);
        }
        return origList;
    }

    DEFINE_HOOK(void*, UserCostumeCollection_FindBy, (void* self, void* predicate, void* mtd)) {
        auto ret = UserCostumeCollection_FindBy_Orig(self, predicate, mtd);
        if (!(Config::unlockAllLiveCostume)) return ret;

        auto this_klass = Il2cppUtils::get_class_from_instance(self);

        std::string thisKlassName(this_klass->name);
        // Campus.Common.User::UserCostumeHeadCollection || Campus.Common.User::UserCostumeCollection
        // 两个 class 的 GetAllList 均使用的父类 Qua.UserDataManagement.UserDataCollectionBase`2 的方法，地址一致
        if (thisKlassName == "UserCostumeHeadCollection" || thisKlassName == "UserCostumeCollection") {
            auto getAllListMtd = Il2cppUtils::il2cpp_class_get_method_from_name(this_klass, "GetAllList", 1);
            if (!getAllListMtd) return ret;
            auto getAllList = reinterpret_cast<void* (*)(void*, void*, void*)>(getAllListMtd->methodPointer);
            auto origList = getAllList(self, nullptr, (void*)getAllListMtd);
            return AugmentUserCostumeList(thisKlassName, origList);
        }

        return ret;
    }

    // CostumePhotoGroup 主表收录的全部服装 ID——游戏自己的“可拍摄（已实装）”白名单
    std::unordered_set<std::string> GetPhotoGroupCostumeIds() {
        std::unordered_set<std::string> ret{};
        auto getMaster = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Master", "MasterManager", "get_CostumePhotoGroupMaster");
        auto masterKlass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.Common.Master", "CostumePhotoGroupMaster");
        auto getCostumeIds = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "CostumePhotoGroup", "get_CostumeIds");
        if (!getMaster || !masterKlass || !getCostumeIds) return ret;
        auto getAll_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(masterKlass->address, "GetAllWithSortByKey", 1);
        if (!getAll_mtd) return ret;
        auto getAll = reinterpret_cast<UnityResolve::UnityType::List<void*>* (*)(void*, int, void*)>(getAll_mtd->methodPointer);

        auto master = getMaster->Invoke<void*>(nullptr);
        if (!master) return ret;
        auto list = getAll(master, 0, (void*)getAll_mtd);
        if (!list) return ret;
        for (auto group : list->ToArray()->ToVector()) {
            if (!group) continue;  // ToVector 含 List 容量内的 null 槽位
            auto rep = getCostumeIds->Invoke<void*>(group);  // RepeatedField<string>
            if (!rep) continue;
            auto rep_klass = Il2cppUtils::get_class_from_instance(rep);
            static auto count_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(rep_klass, "get_Count", 0);
            static auto item_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(rep_klass, "get_Item", 1);
            if (!count_mtd || !item_mtd) continue;
            // 共享泛型：末尾传 MethodInfo*
            auto getCount = reinterpret_cast<int (*)(void*, void*)>(count_mtd->methodPointer);
            auto getItem = reinterpret_cast<Il2cppString* (*)(void*, int, void*)>(item_mtd->methodPointer);
            int n = getCount(rep, (void*)count_mtd);
            for (int i = 0; i < n; ++i) {
                auto s = getItem(rep, i, (void*)item_mtd);
                if (s) ret.emplace(s->ToString());
            }
        }
        return ret;
    }

    // 主表补充 ID：异色 = 与基础服装（baseIds，IdolCardSkin 来源）共享 colorGroupId 的变体；
    // 另加 CostumePhotoGroup 白名单条目；ViewStartTime 在未来的未实装条目跳过。
    // isHead 时返回这些服装引用的头部 ID
    std::vector<std::string> GetMasterCostumeIdsAll(bool isHead, const std::unordered_set<std::string>& baseIds) {
        std::vector<std::string> ret{};
        auto getMaster = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Master", "MasterManager", "get_CostumeMaster");
        auto masterKlass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.Common.Master", "CostumeMaster");
        auto getId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "Costume", "get_Id");
        auto getHeadId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "Costume", "get_CostumeHeadId");
        auto getDefaultHeadId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "Costume", "get_DefaultCostumeHeadId");
        auto getColorGroupId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "Costume", "get_CostumeColorGroupId");
        auto getViewStartTime = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "Costume", "get_ViewStartTime");
        if (!getMaster || !masterKlass || !getId || !getHeadId || !getDefaultHeadId || !getColorGroupId || !getViewStartTime) return ret;
        // 取 1 参重载 GetAllWithSortByKey(sortType)，末尾补隐藏 MethodInfo*
        auto getAll_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(masterKlass->address, "GetAllWithSortByKey", 1);
        if (!getAll_mtd) return ret;
        auto getAll = reinterpret_cast<UnityResolve::UnityType::List<void*>* (*)(void*, int, void*)>(getAll_mtd->methodPointer);

        auto photoAllowed = GetPhotoGroupCostumeIds();
        if (photoAllowed.empty()) return ret;

        auto master = getMaster->Invoke<void*>(nullptr);
        if (!master) return ret;
        auto list = getAll(master, 0, (void*)getAll_mtd);
        if (!list) return ret;
        auto items = list->ToArray()->ToVector();

        // 第一遍：基础服装（IdolCardSkin 来源）与拍摄白名单条目的颜色组 → 允许其全部异色变体
        std::unordered_set<std::string> allowedColorGroups{};
        for (auto item : items) {
            if (!item) continue;  // ToVector 含 List 容量内的 null 槽位
            auto id = getId->Invoke<Il2cppString*>(item);
            if (!id) continue;
            auto idStr = id->ToString();
            if (!photoAllowed.contains(idStr) && !baseIds.contains(idStr)) continue;
            auto cg = getColorGroupId->Invoke<Il2cppString*>(item);
            if (cg && !cg->ToString().empty()) allowedColorGroups.emplace(cg->ToString());
        }

        const auto nowSec = (int64_t)time(nullptr);
        std::unordered_set<std::string> seen{};
        int skippedFuture = 0;
        for (auto item : items) {
            if (!item) continue;
            auto id = getId->Invoke<Il2cppString*>(item);
            if (!id) continue;
            bool allowed = photoAllowed.contains(id->ToString());
            auto viewStart = getViewStartTime->Invoke<int64_t>(item);
            if (viewStart > 4000000000LL) viewStart /= 1000;  // 毫秒 → 秒

            if (!allowed) {
                auto cg = getColorGroupId->Invoke<Il2cppString*>(item);
                allowed = cg && !cg->ToString().empty() && allowedColorGroups.contains(cg->ToString());
            }
            // 独立活动/商店服（如水手服泳装）：无颜色组但有已到期的公开时间
            if (!allowed) allowed = viewStart > 0 && viewStart <= nowSec;
            if (!allowed) continue;

            // 未实装（公开时间在未来）的条目没有资源，进拍摄页会黑屏卡死
            if (viewStart > nowSec) { ++skippedFuture; continue; }

            if (!isHead) {
                if (seen.emplace(id->ToString()).second) ret.emplace_back(id->ToString());
                continue;
            }
            for (auto headGetter : { getHeadId, getDefaultHeadId }) {
                auto headId = headGetter->Invoke<Il2cppString*>(item);
                if (!headId) continue;
                auto headIdStr = headId->ToString();
                if (!headIdStr.empty() && seen.emplace(headIdStr).second) ret.emplace_back(headIdStr);
            }
        }
        if (skippedFuture) Log::InfoFmt("GetMasterCostumeIdsAll(isHead=%d): skipped future entries=%d", isHead, skippedFuture);
        return ret;
    }

    // 把缺失的主表服装/头部克隆成用户记录，直接 Add 进集合本体；
    // 这样 GetAll()（字典 Values 视图，拍摄页 CreateItemModels 用它）等所有读取路径都能看到
    bool AddMissingCostumesToCollection(void* self, const std::string& klassName) {
        UnityResolve::Method *Clone, *getId, *setId;
        GetIdolIdType idType;
        if (klassName == "UserCostumeHeadCollection") {
            static auto head_Clone = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostumeHead", "Clone");
            static auto head_getId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostumeHead", "get_CostumeHeadId");
            static auto head_setId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostumeHead", "set_CostumeHeadId");
            Clone = head_Clone; getId = head_getId; setId = head_setId;
            idType = GetIdolIdType::CostumeHeadId;
        }
        else if (klassName == "UserCostumeCollection") {
            static auto body_Clone = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostume", "Clone");
            static auto body_getId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostume", "get_CostumeId");
            static auto body_setId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Transaction", "UserCostume", "set_CostumeId");
            Clone = body_Clone; getId = body_getId; setId = body_setId;
            idType = GetIdolIdType::CostumeId;
        }
        else return false;
        if (!Clone || !getId || !setId) return false;

        auto collectionKlass = Il2cppUtils::get_class_from_instance(self);
        if (!collectionKlass || klassName != collectionKlass->name) return false;
        // 共享泛型方法必须使用实际运行时集合类型的 MethodInfo，并传入末尾隐藏参数。
        auto getAllListMtd = Il2cppUtils::il2cpp_class_get_method_from_name(collectionKlass, "GetAllList", 1);
        auto addMtd = Il2cppUtils::il2cpp_class_get_method_from_name(collectionKlass, "Add", 1);
        if (!getAllListMtd || !addMtd) return false;
        auto getAllList = reinterpret_cast<void* (*)(void*, void*, void*)>(getAllListMtd->methodPointer);
        auto collectionAdd = reinterpret_cast<void (*)(void*, void*, void*)>(addMtd->methodPointer);
        // Exists 用于 Add 前复核：字典里可能存在 GetAllList 看不到的 key，
        // 重复 Add 会在 native 栈上抛托管异常，直接崩
        auto existsMtd = Il2cppUtils::il2cpp_class_get_method_from_name(collectionKlass, "Exists", 1);
        auto collectionExists = existsMtd
            ? reinterpret_cast<bool (*)(void*, Il2cppString*, void*)>(existsMtd->methodPointer)
            : nullptr;

        auto list = getAllList(self, nullptr, (void*)getAllListMtd);
        Il2cppUtils::Tools::CSListEditor listEditor(list);
        if (listEditor.get_Count() <= 0) return false;  // 无模板可克隆，数据未加载完，等下次调用

        std::unordered_set<std::string> existIds{};
        for (auto i : listEditor) {
            auto id = getId->Invoke<Il2cppString*>(i);
            if (id) existIds.emplace(id->ToString());
        }

        auto allIds = GetIdolMusicIdAll("", idType);
        // 颜色组锚点始终用 body 服装 ID（head 的异色也是通过 body 行的颜色组关联的）
        auto bodyIds = GetIdolMusicIdAll("", GetIdolIdType::CostumeId);
        std::unordered_set<std::string> baseIds(bodyIds.begin(), bodyIds.end());
        auto masterIds = GetMasterCostumeIdsAll(idType == GetIdolIdType::CostumeHeadId, baseIds);
        allIds.insert(allIds.end(), masterIds.begin(), masterIds.end());
        int added = 0;
        for (auto& id : allIds) {
            // emplace 兼做去重：两个来源有重叠，重复 Add 同一 key 会抛异常
            if (id.empty() || !existIds.emplace(id).second) continue;
            auto idStr = Il2cppString::New(id);
            if (collectionExists && collectionExists(self, idStr, (void*)existsMtd)) continue;
            auto clone = Clone->Invoke<void*>(listEditor.get_Item(0));
            setId->Invoke<void>(clone, idStr);
            collectionAdd(self, clone, (void*)addMtd);
            ++added;
        }
        Log::InfoFmt("Costume collection augment: %s, added=%d", klassName.c_str(), added);
        return true;
    }

    // 集合当前条目数，取不到返回 -1
    int GetUserDataCollectionCount(void* self, void* klass) {
        auto mtd = Il2cppUtils::il2cpp_class_get_method_from_name(klass, "get_Count", 0);
        if (!mtd) return -1;
        return reinterpret_cast<int (*)(void*, void*)>(mtd->methodPointer)(self, (void*)mtd);
    }

    DEFINE_HOOK(void*, UserDataCollection_GetAll, (void* self, void* mtd)) {
        if (Config::unlockAllLiveCostume) {
            auto this_klass = Il2cppUtils::get_class_from_instance(self);
            const char* klassName = this_klass ? this_klass->name : nullptr;
            // GetAll 是父类共享泛型实现，游戏内所有 UserDataCollection 都会命中这里，
            // 属于热路径，先用 strcmp 早退，别构造 std::string
            if (klassName && (strcmp(klassName, "UserCostumeCollection") == 0
                              || strcmp(klassName, "UserCostumeHeadCollection") == 0)) {
                // 按实例指针记住"已补过"，再用条目数复核：Boehm GC 不移动对象，但会复用
                // 已释放的地址，新集合落到旧地址上时条目数对不上，于是重新补一次。
                // 取不到 Count（返回 -1）时退化成"每个指针只补一次"的旧行为。
                static std::unordered_map<void*, int> augmentedCounts{};
                const auto it = augmentedCounts.find(self);
                if (it == augmentedCounts.end() || it->second != GetUserDataCollectionCount(self, this_klass)) {
                    if (AddMissingCostumesToCollection(self, klassName)) {
                        augmentedCounts[self] = GetUserDataCollectionCount(self, this_klass);
                    }
                }
            }
        }
        return UserDataCollection_GetAll_Orig(self, mtd);
    }

    DEFINE_HOOK(bool, PhotographyCostumeSettingListItemModel_get_IsDisabled, (void* self, void* mtd)) {
        return Config::unlockAllLiveCostume
            ? false
            : PhotographyCostumeSettingListItemModel_get_IsDisabled_Orig(self, mtd);
    }

    void* AddPhotographyIdolSkinItems(void* list, const std::string& characterId,
                                      UnityResolve::Method* getItem, UnityResolve::Method* getId) {
        if (!list || characterId.empty() || !getItem || !getId) return list;

        static auto get_IdolCardSkinMaster = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Master", "MasterManager", "get_IdolCardSkinMaster");
        static auto Master_GetAllWithSortByKey = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Master", "IdolCardSkinMaster", "GetAllWithSortByKey");
        static auto IdolCardSkin_get_IdolCardId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "get_IdolCardId");
        if (!get_IdolCardSkinMaster || !Master_GetAllWithSortByKey || !IdolCardSkin_get_IdolCardId) return list;

        Il2cppUtils::Tools::CSListEditor listEditor(list);
        std::unordered_set<std::string> ids;
        for (auto item : listEditor) {
            auto id = getId->Invoke<Il2cppString*>(item);
            if (id) ids.emplace(id->ToString());
        }

        auto idolCardSkinMaster = get_IdolCardSkinMaster->Invoke<void*>(nullptr);
        auto idolCardSkinList = idolCardSkinMaster
            ? Master_GetAllWithSortByKey->Invoke<UnityResolve::UnityType::List<void*>*>(idolCardSkinMaster, 0, nullptr)
            : nullptr;
        if (!idolCardSkinList) return list;

        int added = 0;
        const auto cardPrefix = "i_card-" + characterId;
        for (auto idolCardSkin : idolCardSkinList->ToArray()->ToVector()) {
            if (!idolCardSkin) continue;  // ToVector 会包含 List 容量内的 null 槽位，与 GetIdolMusicIdAll 一致
            auto idolCardId = IdolCardSkin_get_IdolCardId->Invoke<Il2cppString*>(idolCardSkin);
            if (!idolCardId || !idolCardId->ToString().starts_with(cardPrefix)) continue;

            auto item = getItem->Invoke<void*>(idolCardSkin);
            auto id = item ? getId->Invoke<Il2cppString*>(item) : nullptr;
            if (id && ids.emplace(id->ToString()).second) {
                listEditor.Add(item);
                ++added;
            }
        }
        Log::InfoFmt("Photography add: character=%s, added=%d", characterId.c_str(), added);
        return list;
    }

    DEFINE_HOOK(void*, PhotographyCostumeSettingData_GetCostumes,
                (void* self, Il2cppString* characterId, void* mtd)) {
        auto ret = PhotographyCostumeSettingData_GetCostumes_Orig(self, characterId, mtd);
        if (!(Config::unlockAllLiveCostume)) return ret;

        static auto getItem = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "GetCostume");
        static auto getId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "Costume", "get_Id");
        return AddPhotographyIdolSkinItems(ret, characterId ? characterId->ToString() : "", getItem, getId);
    }

    DEFINE_HOOK(void*, PhotographyCostumeSettingData_GetCostumeHeads,
                (void* self, Il2cppString* characterId, void* mtd)) {
        auto ret = PhotographyCostumeSettingData_GetCostumeHeads_Orig(self, characterId, mtd);
        if (!(Config::unlockAllLiveCostume)) return ret;

        static auto getItem = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "IdolCardSkin", "GetCostumeHead");
        static auto getId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "CostumeHead", "get_Id");
        return AddPhotographyIdolSkinItems(ret, characterId ? characterId->ToString() : "", getItem, getId);
    }

    // ---- 技能卡皮肤（ProduceCardSkin）：没有专属皮也播专属皮的演出 ----
    // 考试内所有皮肤表现都由 ExamCardData.ProduceCardSkinId 派生：
    //   PrePlayCardAsync -> PlayCutInAsync(skinId) -> TryGetCutInParams -> mov_{id}_skillcard.usm + cutInType
    //   ExamCardButtonImage.SetCard -> GetThumbnailLoopMovieName(skinId) -> 手牌循环缩略图
    // 所以在这个 getter 上，把「没挂皮肤」的卡补成主表里同 ProduceCardId、CutInType 最高的专属皮即可。
    // 注意：该 getter 另有 ExamDataSerializeData / ExamParameterModel 两个读取方，
    // 伪造的 id 会进考试状态序列化和 play log（竞赛回放会上传），纯本地表现之外的副作用仅此。
    std::unordered_map<std::string, std::string> produceCardSkinCutInRemap{};  // produceCardId -> 专属皮 id
    bool produceCardSkinCutInRemapBuilt = false;

    void BuildProduceCardSkinCutInRemap() {
        if (produceCardSkinCutInRemapBuilt) return;
        static auto getMaster = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Master", "MasterManager", "get_ProduceCardSkinMaster");
        static auto masterKlass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.Common.Master", "ProduceCardSkinMaster");
        static auto getId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "ProduceCardSkin", "get_Id");
        static auto getCardId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "ProduceCardSkin", "get_ProduceCardId");
        static auto getCutInType = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master", "ProduceCardSkin", "get_CutInType");
        if (!getMaster || !masterKlass || !getId || !getCardId || !getCutInType) return;
        // 取 1 参重载 GetAllWithSortByKey(sortType)，末尾补隐藏 MethodInfo*
        static auto getAll_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(masterKlass->address, "GetAllWithSortByKey", 1);
        if (!getAll_mtd) return;
        auto getAll = reinterpret_cast<UnityResolve::UnityType::List<void*>* (*)(void*, int, void*)>(getAll_mtd->methodPointer);

        auto master = getMaster->Invoke<void*>(nullptr);
        if (!master) return;
        auto list = getAll(master, 0, (void*)getAll_mtd);
        if (!list) return;

        // produceCardId -> (最高 cutInType, 皮肤 id)。没有 cut-in 的皮抄过来也没演出，直接跳过
        std::unordered_map<std::string, std::pair<int, std::string>> best{};
        int valid = 0, withCutIn = 0;
        for (auto item : list->ToArray()->ToVector()) {
            if (!item) continue;  // ToVector 含 List 容量内的 null 槽位
            auto id = getId->Invoke<Il2cppString*>(item);
            auto cardId = getCardId->Invoke<Il2cppString*>(item);
            if (!id || !cardId) continue;
            ++valid;
            // ProduceCardSkinCutInType: Unknown=0 / Small=1 / Mid=2 / Grand=3
            const int cutIn = getCutInType->Invoke<int>(item);
            if (cutIn <= 0) continue;
            ++withCutIn;
            auto& slot = best[cardId->ToString()];
            if (cutIn > slot.first) slot = { cutIn, id->ToString() };
        }
        if (!valid) return;  // 主表还没加载，下次再建

        for (const auto& [cardId, slot] : best) produceCardSkinCutInRemap.emplace(cardId, slot.second);
        produceCardSkinCutInRemapBuilt = true;
        Log::InfoFmt("ProduceCardSkin cut-in remap built: %zu cards (rows=%d, withCutIn=%d)",
                     produceCardSkinCutInRemap.size(), valid, withCutIn);
    }

    // 卡本身没挂皮肤时，按 produceCardId 补一个带 cut-in 的皮肤 id；
    // 已经挂了皮肤的走原样，不覆盖玩家自己的选择
    DEFINE_HOOK(Il2cppString*, ExamCardData_get_ProduceCardSkinId, (void* self, void* mtd)) {
        auto ret = ExamCardData_get_ProduceCardSkinId_Orig(self, mtd);
        if (!Config::dbgMode) return ret;
        if (ret && !ret->ToString().empty()) return ret;

        static auto ExamCardData_get_Id = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.InGame.Card", "ExamCardData", "get_Id");
        if (!ExamCardData_get_Id) return ret;
        auto cardId = ExamCardData_get_Id->Invoke<Il2cppString*>(self);
        if (!cardId) return ret;

        BuildProduceCardSkinCutInRemap();
        auto it = produceCardSkinCutInRemap.find(cardId->ToString());
        return it == produceCardSkinCutInRemap.end() ? ret : Il2cppString::New(it->second);
    }

    void* getCompletedUniTask() {
        static auto unitask_klass = Il2cppUtils::GetClass("UniTask.dll", "Cysharp.Threading.Tasks", "UniTask");
        static auto CompletedTask_field = unitask_klass->Get<UnityResolve::Field>("CompletedTask");
        auto ret = UnityResolve::Invoke<void*>("il2cpp_object_new", unitask_klass->address);
        UnityResolve::Invoke<void>("il2cpp_field_static_get_value", CompletedTask_field->address, ret);
        return ret;
    }

#ifdef GKMS_WINDOWS
    // 绕过切歌时的等待以及网络请求
    DEFINE_HOOK(void*, Produce_ViewPictureBookLiveAsync, (void* retstr, Il2cppString* musicId, Il2cppString* characterId,
        void* ct, void* callOption, void* errorHandlerIl, Il2cppString* requestIdForResponseCache, void* mtd)) {

        // Log::DebugFmt("Produce_ViewPictureBookLiveAsync: %s - %s", musicId->ToString().c_str(), characterId->ToString().c_str());
        if (Config::dbgMode && Config::unlockAllLive) return getCompletedUniTask();
        return Produce_ViewPictureBookLiveAsync_Orig(retstr, musicId, characterId, ct, callOption, errorHandlerIl, requestIdForResponseCache, mtd);
    }
#else
    DEFINE_HOOK(void*, Produce_ViewPictureBookLiveAsync, (void* retstr, void* musicId, void* characterId,
        void* ct, void* callOption, void* errorHandlerIl, void* requestIdForResponseCache, void* mtd, void* wenhao)) {

        // Log::DebugFmt("Produce_ViewPictureBookLiveAsync: %s - %s", musicId->ToString().c_str(), characterId->ToString().c_str());
        if (Config::dbgMode && Config::unlockAllLive) return getCompletedUniTask();
        return Produce_ViewPictureBookLiveAsync_Orig(retstr, musicId, characterId, ct, callOption, errorHandlerIl, requestIdForResponseCache, mtd, wenhao);
    }
#endif // GKMS_WINDOWS


    void* PictureBookWindowPresenter_instance = nullptr;
    std::string PictureBookWindowPresenter_charaId;
    DEFINE_HOOK(void*, PictureBookWindowPresenter_GetLiveMusics, (void* self, Il2cppString* charaId, void* mtd)) {
        // Log::DebugFmt("GetLiveMusics: %s", charaId->ToString().c_str());

        if (Config::dbgMode && Config::unlockAllLive) {
            PictureBookWindowPresenter_instance = self;
            PictureBookWindowPresenter_charaId = charaId ? charaId->ToString() : "";
            Log::DebugFmt("GetLiveMusics passthrough: self: %p, charaId: %s",
                          self, PictureBookWindowPresenter_charaId.c_str());
        }

        return PictureBookWindowPresenter_GetLiveMusics_Orig(self, charaId, mtd);
    }

    DEFINE_HOOK(void, PictureBookLiveSelectScreenModel_ctor, (void* self, void* transitionParam, UnityResolve::UnityType::List<void*>* musics, void* mtd)) {
        // Log::DebugFmt("PictureBookLiveSelectScreenModel_ctor");

        if (Config::dbgMode && Config::unlockAllLive) {
            static auto GetLiveMusics = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.OutGame",
                                                               "PictureBookWindowPresenter", "GetLiveMusics");
            if (PictureBookWindowPresenter_instance && !PictureBookWindowPresenter_charaId.empty()) {
                auto fullMusics = GetLiveMusics->Invoke<UnityResolve::UnityType::List<void*>*>(PictureBookWindowPresenter_instance,
                                                               Il2cppString::New(PictureBookWindowPresenter_charaId));
                return PictureBookLiveSelectScreenModel_ctor_Orig(self, transitionParam, fullMusics, mtd);
            }
        }

        return PictureBookLiveSelectScreenModel_ctor_Orig(self, transitionParam, musics, mtd);
    }

    bool needRestoreHides = false;
    DEFINE_HOOK(void*, PictureBookLiveSelectScreenPresenter_MoveLiveScene, (void* self, void* produceLive, bool isPlayCharacterFocusCamera, void* mtd)) {
        needRestoreHides = false;
        // Log::InfoFmt("MoveLiveScene: characterId: %s, idolCardId: %s, costumeId: %s, costumeHeadId: %s,",
        //              characterId->ToString().c_str(), idolCardId->ToString().c_str(), costumeId->ToString().c_str(), costumeHeadId->ToString().c_str());

        /*
         characterId: hski, costumeId: hski-cstm-0002, costumeHeadId: costume_head_hski-cstm-0002,
         characterId: shro, costumeId: shro-cstm-0006, costumeHeadId: costume_head_shro-cstm-0006,
         */
        /*
        if (Config::dbgMode && Config::enableLiveCustomeDress) {
            // 修改 LiveFixedData_GetCharacter 可以更改 Loading 角色和演唱者名字，而不变更实际登台人
            return PictureBookLiveSelectScreenPresenter_MoveLiveScene_Orig(self, produceLive, characterId, idolCardId,
                                                                           Config::liveCustomeCostumeId.empty() ? costumeId : Il2cppString::New(Config::liveCustomeCostumeId),
                                                                           Config::liveCustomeHeadId.empty() ? costumeHeadId : Il2cppString::New(Config::liveCustomeHeadId),
                                                                           mtd);
        }
         */
        // return PictureBookLiveSelectScreenPresenter_MoveLiveScene_Orig(self, produceLive, characterId, idolCardId, costumeId, costumeHeadId, mtd);
        return PictureBookLiveSelectScreenPresenter_MoveLiveScene_Orig(self, produceLive, isPlayCharacterFocusCamera, mtd);
    }

    // 进入 Live 时歌词默认显示：仅对每个 Presenter 实例的第一次设置强制 true，
    // 之后（玩家的手动开关）原样透传，不再覆盖关闭操作。
    std::unordered_set<void*> g_lyricsInitialForced{};

    DEFINE_HOOK(void, LiveSceneModel_set_IsLyricsActive, (void* self, bool value, void* mtd)) {
        return LiveSceneModel_set_IsLyricsActive_Orig(self, value, mtd);
    }

    DEFINE_HOOK(void, LiveScenePresenter_SetLyricsActive, (void* self, bool value, void* mtd)) {
        if (Config::dbgMode && Config::unlockAllLive && self && g_lyricsInitialForced.insert(self).second) {
            value = true;
        }
        return LiveScenePresenter_SetLyricsActive_Orig(self, value, mtd);
    }

    DEFINE_HOOK(void, LiveSceneContentView_SetLyricsTextActive, (void* self, bool value, void* mtd)) {
        return LiveSceneContentView_SetLyricsTextActive_Orig(self, value, mtd);
    }

    // Debug auto photography: expose 10/20/30 instead of the game's original choices.
    DEFINE_HOOK(void*, LiveUtility_AutoPhotoCountTypeValues, (void* mtd)) {
        auto* counts = reinterpret_cast<UnityResolve::UnityType::Array<int>*>(
            LiveUtility_AutoPhotoCountTypeValues_Orig(mtd));
        if (!Config::dbgMode || !counts) return counts;

        if (counts->max_length < 3) {
            static std::atomic_bool warned{ false };
            if (!warned.exchange(true)) {
                Log::ErrorFmt("Auto photo count array has insufficient length (array=%p, length=%llu)",
                              counts, static_cast<unsigned long long>(counts->max_length));
            }
            return counts;
        }

        counts->At(0) = 10;
        counts->At(1) = 20;
        counts->At(2) = 30;

        static std::atomic_bool logged{ false };
        if (!logged.exchange(true)) Log::Info("Auto photo count options set to 10/20/30");
        return counts;
    }

    // Keep existing settings meaningful after replacing the old 10/5/1 choices.
    DEFINE_HOOK(int, LiveUtility_GetAutoPhotoLimitCount, (void* mtd)) {
        const int count = LiveUtility_GetAutoPhotoLimitCount_Orig(mtd);
        if (!Config::dbgMode) return count;
        if (count == 1 || count == 3) return 30;
        if (count == 5) return 20;
        return count;
    }

    // std::string lastMusicId;
#ifdef GKMS_WINDOWS
    DEFINE_HOOK(void*, PictureBookLiveSelectScreenPresenter_OnSelectMusic, (void* retstr, void* self, void* itemModel, void* ct, void* mtd)) {
        // if (!itemModel) return nullptr;
        return PictureBookLiveSelectScreenPresenter_OnSelectMusic_Orig(retstr, self, itemModel, ct, mtd);
    }
#else
    DEFINE_HOOK(void, PictureBookLiveSelectScreenPresenter_OnSelectMusic, (void* self, void* itemModel, void* ct, void* mtd)) {
        /*  // 修改角色后，Live 结束返回时, itemModel 为 null
        Log::DebugFmt("OnSelectMusic itemModel at %p", itemModel);

        static auto GetMusic = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.OutGame",
                                                      "PlaylistMusicContext", "GetMusic");
        static auto GetCurrMusic = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.OutGame.PictureBook",
                                                      "PictureBookLiveSelectMusicListItemModel", "get_Music");
        static auto GetMusicId = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master",
                                                          "Music", "get_Id");

        static auto PictureBookLiveSelectMusicListItemModel_klass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.OutGame.PictureBook",
                                                                                          "PictureBookLiveSelectMusicListItemModel");
        static auto PictureBookLiveSelectMusicListItemModel_ctor = Il2cppUtils::GetMethod("Assembly-CSharp.dll", "Campus.OutGame.PictureBook",
                                                                                          "PictureBookLiveSelectMusicListItemModel", ".ctor", {"*", "*"});

        if (!itemModel) {
            Log::DebugFmt("OnSelectMusic block", itemModel);
            auto music = GetMusic->Invoke<void*>(lastMusicId);
            auto newItemModel = PictureBookLiveSelectMusicListItemModel_klass->New<void*>();
            PictureBookLiveSelectMusicListItemModel_ctor->Invoke<void>(newItemModel, music, false);

            return PictureBookLiveSelectScreenPresenter_OnSelectMusic_Orig(self, newItemModel, isFirst, mtd);
        }

        if (itemModel) {
            auto currMusic = GetCurrMusic->Invoke<void*>(itemModel);
            auto musicId = GetMusicId->Invoke<Il2cppString*>(currMusic);
            lastMusicId = musicId->ToString();
        }*/
        if (!itemModel) return;
        return PictureBookLiveSelectScreenPresenter_OnSelectMusic_Orig(self, itemModel, ct, mtd);
    }
#endif

    DEFINE_HOOK(bool, VLDOF_IsActive, (void* self)) {
        if (FreeCameraWritesEnabled()) return false;
        return VLDOF_IsActive_Orig(self);
    }

    DEFINE_HOOK(void, CampusQualityManager_set_TargetFrameRate, (void* self, float value)) {
        // Log::InfoFmt("CampusQualityManager_set_TargetFrameRate: %f", value);
        const auto configFps = Config::targetFrameRate;
        CampusQualityManager_set_TargetFrameRate_Orig(self, configFps == 0 ? value : (float)configFps);
    }

    DEFINE_HOOK(void, CampusQualityManager_ApplySetting, (void* self, int qualitySettingsLevel, int maxBufferPixel, float renderScale, int volumeIndex)) {
        if (Config::targetFrameRate != 0) {
            CampusQualityManager_set_TargetFrameRate_Orig(self, Config::targetFrameRate);
        }
        if (Config::useCustomeGraphicSettings) {
            static auto SetReflectionQuality = Il2cppUtils::GetMethod("campus-submodule.Runtime.dll", "Campus.Common",
                                                                      "CampusQualityManager", "SetReflectionQuality");
            static auto SetLODQuality = Il2cppUtils::GetMethod("campus-submodule.Runtime.dll", "Campus.Common",
                                                               "CampusQualityManager", "SetLODQuality");

            static auto Enum_GetValues = Il2cppUtils::GetMethod("mscorlib.dll", "System", "Enum", "GetValues");

            static auto QualityLevel_klass = Il2cppUtils::GetClass("campus-submodule.Runtime.dll", "", "QualityLevel");

            static auto values = Enum_GetValues->Invoke<UnityResolve::UnityType::Array<int>*>(QualityLevel_klass->GetType())->ToVector();
            if (values.empty()) {
                values = {0x0, 0xa, 0x14, 0x1e, 0x28, 0x64};
            }
            if (Config::lodQualityLevel >= values.size()) Config::lodQualityLevel = values.size() - 1;
            if (Config::reflectionQualityLevel >= values.size()) Config::reflectionQualityLevel = values.size() - 1;

            SetLODQuality->Invoke<void>(self, values[Config::lodQualityLevel]);
            SetReflectionQuality->Invoke<void>(self, values[Config::reflectionQualityLevel]);

            qualitySettingsLevel = Config::qualitySettingsLevel;
            maxBufferPixel = Config::maxBufferPixel;
            renderScale = Config::renderScale;
            volumeIndex = Config::volumeIndex;

            Log::ShowToastFmt("ApplySetting\nqualityLevel: %d, maxBufferPixel: %d\nenderScale: %f, volumeIndex: %d\nLODQualityLv: %d, ReflectionLv: %d",
                              qualitySettingsLevel, maxBufferPixel, renderScale, volumeIndex, Config::lodQualityLevel, Config::reflectionQualityLevel);
        }

        CampusQualityManager_ApplySetting_Orig(self, qualitySettingsLevel, maxBufferPixel, renderScale, volumeIndex);
    }

    DEFINE_HOOK(void, UIManager_UpdateRenderTarget, (UnityResolve::UnityType::Vector2 ratio, void* mtd)) {
        // const auto resolution = GetResolution();
        // Log::DebugFmt("UIManager_UpdateRenderTarget: %f, %f", ratio.x, ratio.y);
        return UIManager_UpdateRenderTarget_Orig(ratio, mtd);
    }

    DEFINE_HOOK(void, VLSRPCameraController_UpdateRenderTarget, (void* self, int width, int height, bool forceAlpha, void* method)) {
        // const auto resolution = GetResolution();
        // Log::DebugFmt("VLSRPCameraController_UpdateRenderTarget: %d, %d", width, height);
        return VLSRPCameraController_UpdateRenderTarget_Orig(self, width, height, forceAlpha, method);
    }

    DEFINE_HOOK(void*, VLUtility_GetLimitedResolution, (int32_t screenWidth, int32_t screenHeight,
            UnityResolve::UnityType::Vector2 aspectRatio, int32_t maxBufferPixel, float bufferScale, bool firstCall)) {

        if (Config::useCustomeGraphicSettings && (Config::renderScale > 1.0f)) {
            screenWidth *= Config::renderScale;
            screenHeight *= Config::renderScale;
        }
        //Log::DebugFmt("VLUtility_GetLimitedResolution: %d, %d, %f, %f", screenWidth, screenHeight, aspectRatio.x, aspectRatio.y);
        return VLUtility_GetLimitedResolution_Orig(screenWidth, screenHeight, aspectRatio, maxBufferPixel, bufferScale, firstCall);
    }


    DEFINE_HOOK(void, CampusActorModelParts_OnRegisterBone, (void* self, Il2cppString** name, UnityResolve::UnityType::Transform* bone)) {
        CampusActorModelParts_OnRegisterBone_Orig(self, name, bone);
        // Log::DebugFmt("CampusActorModelParts_OnRegisterBone: %s, %p", (*name)->ToString().c_str(), bone);
    }

    bool InitBodyParts() {
        static auto isInit = false;
        if (isInit) return true;

        const auto Enum_GetValues = Il2cppUtils::GetMethod("mscorlib.dll", "System", "Enum", "GetValues");
        const auto Enum_GetNames = Il2cppUtils::GetMethod("mscorlib.dll", "System", "Enum", "GetNames");

        const auto HumanBodyBones_klass = Il2cppUtils::GetClass(
                "UnityEngine.AnimationModule.dll", "UnityEngine", "HumanBodyBones");

        const auto values = Enum_GetValues->Invoke<UnityResolve::UnityType::Array<int>*>(HumanBodyBones_klass->GetType())->ToVector();
        const auto names = Enum_GetNames->Invoke<UnityResolve::UnityType::Array<Il2cppString*>*>(HumanBodyBones_klass->GetType())->ToVector();
        if (values.size() != names.size()) {
            Log::ErrorFmt("InitBodyParts Error: values count: %ld, names count: %ld", values.size(), names.size());
            return false;
        }

        std::vector<std::string> namesVec{};
        namesVec.reserve(names.size());
        for (auto i :names) {
            namesVec.push_back(i->ToString());
        }
        GKCamera::bodyPartsEnum = Misc::CSEnum(namesVec, values);
        GKCamera::bodyPartsEnum.SetIndex(GKCamera::bodyPartsEnum.GetValueByName("Head"));
        isInit = true;
        return true;
    }

    void HideHead(UnityResolve::UnityType::GameObject* obj, const bool isFace) {
        static UnityResolve::UnityType::GameObject* lastFaceObj = nullptr;
        static UnityResolve::UnityType::GameObject* lastHairObj = nullptr;

#define lastHidedObj (isFace ? lastFaceObj : lastHairObj)

       static auto get_activeInHierarchy = reinterpret_cast<bool (*)(void*)>(
                Il2cppUtils::il2cpp_resolve_icall("UnityEngine.GameObject::get_activeInHierarchy()"));

        const auto isFirstPerson = GKCamera::GetCameraMode() == GKCamera::CameraMode::FIRST_PERSON;

        if (isFirstPerson && obj) {
            if (obj == lastHidedObj) return;
            if (lastHidedObj && IsNativeObjectAlive(lastHidedObj) && get_activeInHierarchy(lastHidedObj)) {
                lastHidedObj->SetActive(true);
            }
            if (IsNativeObjectAlive(obj)) {
                obj->SetActive(false);
                lastHidedObj = obj;
            }
        }
        else {
            if (lastHidedObj && IsNativeObjectAlive(lastHidedObj)) {
                lastHidedObj->SetActive(true);
                lastHidedObj = nullptr;
            }
        }
    }

    // Pre-original work for the shared actor update: subtitles first, then the
    // camera follow cache / head hiding. It never calls the game original; in
    // the standalone build the detour below does that, and the hosted build lets
    // the loader call it exactly once between the before and after phases.
    void CampusActorController_LateUpdate_Pre(void* self) {
#ifndef GKMS_CAMERA_ONLY
        HomeVoiceSubtitle::Tick();
#endif
        if (!Config::enableFreeCamera || (GKCamera::GetCameraMode() == GKCamera::CameraMode::FREE)) {
            if (needRestoreHides) {
                needRestoreHides = false;
                HideHead(nullptr, false);
                HideHead(nullptr, true);
            }
            return;
        }

        static auto CampusActorController_klass = Il2cppUtils::GetClass("campus-submodule.Runtime.dll",
                                                                        "Campus.Common", "CampusActorController");
        if (!CampusActorController_klass) return;
        static auto rootBody_field = CampusActorController_klass->Get<UnityResolve::Field>("_rootBody");
        static auto parentKlass = UnityResolve::Invoke<void*>("il2cpp_class_get_parent", CampusActorController_klass->address);
        if (!rootBody_field || !parentKlass) return;

        static auto GetHumanBodyBoneTransform_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(parentKlass, "GetHumanBodyBoneTransform", 1);
        static auto GetHumanBodyBoneTransform = reinterpret_cast<UnityResolve::UnityType::Transform* (*)(void*, int)>(
                GetHumanBodyBoneTransform_mtd->methodPointer
                );
        static auto get_index_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(CampusActorController_klass->address, "get_index", 0);
        static auto get_Index = get_index_mtd ? reinterpret_cast<int (*)(void*)>(
                get_index_mtd->methodPointer) : [](void*){return 0;};

        const auto currIndex = get_Index(self);
        if (currIndex == GKCamera::followCharaIndex) {
            static auto initPartsSuccess = InitBodyParts();
            static auto headBodyId = initPartsSuccess ? GKCamera::bodyPartsEnum.GetValueByName("Head") : 0xA;
            const auto isFirstPerson = GKCamera::GetCameraMode() == GKCamera::CameraMode::FIRST_PERSON;

            auto targetTrans = GetHumanBodyBoneTransform(self,
                                                         isFirstPerson ? headBodyId : GKCamera::bodyPartsEnum.GetCurrent().second);

            if (targetTrans) {
                cacheTrans = targetTrans;
                cacheRotation = cacheTrans->GetRotation();
                cachePosition = cacheTrans->GetPosition();
                cacheForward = cacheTrans->GetForward();
                cacheLookAt = cacheTrans->GetPosition() + cacheTrans->GetForward() * 3;

                auto rootBody = Il2cppUtils::ClassGetFieldValue<UnityResolve::UnityType::Transform*>(self, rootBody_field);
                auto rootModel = rootBody->GetParent();
                auto rootModelChildCount = rootModel->GetChildCount();
                for (int i = 0; i < rootModelChildCount; i++) {
                    auto rootChild = rootModel->GetChild(i);
                    const auto childName = rootChild->GetName();
                    if (childName == "Root_Face") {
                        for (int n = 0; n < rootChild->GetChildCount(); n++) {
                            auto vLSkinningRenderer = rootChild->GetChild(n);
                            if (vLSkinningRenderer->GetName() == "VLSkinningRenderer") {
                                HideHead(vLSkinningRenderer->GetGameObject(), true);
                                needRestoreHides = true;
                            }
                        }
                    }
                    else if (childName == "Root_Hair") {
                        HideHead(rootChild->GetGameObject(), false);
                        needRestoreHides = true;
                    }
                }
            }
            else {
                cacheTrans = nullptr;
            }

        }
    }

#ifdef GKMS_HOSTED
    // The loader owns the only detour on CampusActorController::LateUpdate. It
    // calls this in its before phase and calls the original exactly once itself,
    // so this must not acquire the target address.
    void HostedActorEntryBefore(void*, void* actor) {
        // Bounded evidence that the shared entry reaches this plugin before the
        // game original: first three frames, then a rare heartbeat.
        if (GkmsHosted::DiagnosticsEnabled()) {
            static std::atomic<uint64_t> invocations{0};
            const auto ordinal = invocations.fetch_add(1, std::memory_order_relaxed) + 1;
            if (ordinal <= 3 || ordinal % 600 == 0) {
                Log::InfoFmt("[Hosted] actor before-phase #%llu actor=%p",
                    static_cast<unsigned long long>(ordinal), actor);
            }
        }
        CampusActorController_LateUpdate_Pre(actor);
    }
#else
    DEFINE_HOOK(void, CampusActorController_LateUpdate, (void* self, void* mtd)) {
        CampusActorController_LateUpdate_Pre(self);
        CampusActorController_LateUpdate_Orig(self, mtd);
    }
#endif

    bool ShouldLoginAsIOS() {
#ifdef GKMS_WINDOWS
        return Config::loginAsIOS && dmmAuthenticated.load();
#else
        return Config::loginAsIOS;
#endif
    }

    DEFINE_HOOK(bool, PlatformInformation_get_IsAndroid, ()) {
        if (ShouldLoginAsIOS()) {
            return false;
        }
        // Log::DebugFmt("PlatformInformation_get_IsAndroid: 0x%x", ret);
        return PlatformInformation_get_IsAndroid_Orig();
    }

    DEFINE_HOOK(bool, PlatformInformation_get_IsIOS, ()) {
        if (ShouldLoginAsIOS()) {
            return true;
        }
        // Log::DebugFmt("PlatformInformation_get_IsIOS: 0x%x", ret);
        return PlatformInformation_get_IsIOS_Orig();
    }

#ifdef GKMS_WINDOWS
    void ProcessApiBase(void* self);
#endif

    DEFINE_HOOK(Il2cppString*, ApiBase_GetPlatformString, (void* self, void* mtd)) {
        if (ShouldLoginAsIOS()) {
            return Il2cppString::New("iOS");
        }
#ifdef GKMS_WINDOWS
        ProcessApiBase(self);
#endif
        // Log::DebugFmt("ApiBase_GetPlatformString: %s", ret->ToString().c_str());
        return ApiBase_GetPlatformString_Orig(self, mtd);
    }

    void ProcessApiBase(void* self) {
        static void* processedIOS = nullptr;

        if (ShouldLoginAsIOS()) {
            if (self == processedIOS) return;

            static auto ApiBase_klass = Il2cppUtils::get_class_from_instance(self);
            static auto platform_field = UnityResolve::Invoke<Il2cppUtils::FieldInfo*>("il2cpp_class_get_field_from_name", ApiBase_klass, "_platform");
             auto platform = Il2cppUtils::ClassGetFieldValue<Il2cppString*>(self, platform_field);
             Log::DebugFmt("ProcessApiBase platform: %s", platform ? platform->ToString().c_str() : "null");
             if (platform) {
                 const auto origPlatform = platform->ToString();
                 if (origPlatform != "iOS") {
                     Il2cppUtils::ClassSetFieldValue(self, platform_field, Il2cppString::New("iOS"));
                     processedIOS = self;
                 }
             }
             else {
                 Il2cppUtils::ClassSetFieldValue(self, platform_field, Il2cppString::New("iOS"));
                 processedIOS = self;
             }
        }
        else {
            if (processedIOS) {
                Log::DebugFmt("Restore API");
                static auto ApiBase_klass = Il2cppUtils::get_class_from_instance(self);
                static auto platform_field = UnityResolve::Invoke<Il2cppUtils::FieldInfo*>("il2cpp_class_get_field_from_name", ApiBase_klass, "_platform");
#ifdef GKMS_WINDOWS
                Il2cppUtils::ClassSetFieldValue(self, platform_field, Il2cppString::New("dmm"));
#else
                Il2cppUtils::ClassSetFieldValue(self, platform_field, Il2cppString::New("Android"));
#endif
                processedIOS = nullptr;
            }
        }
    }

    DEFINE_HOOK(void, ApiBase_ctor, (void* self, void* mtd)) {
        ApiBase_ctor_Orig(self, mtd);
        ProcessApiBase(self);
    }

    DEFINE_HOOK(void*, ApiBase_get_Instance, (void* mtd)) {
        auto ret = ApiBase_get_Instance_Orig(mtd);
        if (ret) {
            ProcessApiBase(ret);
        }
        return ret;
    }

#ifdef GKMS_WINDOWS
    // DMM Only
    DEFINE_HOOK(void*, WindowHandle_SetWindowLong, (int32_t nIndex, intptr_t dwNewLong, void* mtd)) {
        if (GakumasLocal::Config::dmmUnlockSize) {
            // Log::DebugFmt("WindowHandle_SetWindowLong: %d, %p\n", nIndex, dwNewLong);

            if (nIndex == GWLP_WNDPROC) {
                return 0;
            }
        }

		return WindowHandle_SetWindowLong_Orig(nIndex, dwNewLong, mtd);
    }

    // DMM Only
	void SetResolution(int width, int height, bool fullscreen) {
		static auto Screen_SetResolution = reinterpret_cast<void (*)(UINT, UINT, UINT, void*)>(
            Il2cppUtils::il2cpp_resolve_icall("UnityEngine.Screen::SetResolution_Injected(System.Int32,System.Int32,UnityEngine.FullScreenMode,UnityEngine.RefreshRate&)"));

        int64_t v8[3];
        v8[0] = 0x100000000LL;
		Screen_SetResolution(width, height, 2 * !fullscreen + 1, v8);
	}

    // DMM Only
    DEFINE_HOOK(void, WindowManager_ApplyOrientationSettings, (int orientation, void* method)) {
        if (!GakumasLocal::Config::dmmUnlockSize) return WindowManager_ApplyOrientationSettings_Orig(orientation, method);

        static auto get_Height = reinterpret_cast<int (*)()>(Il2cppUtils::il2cpp_resolve_icall("UnityEngine.Screen::get_height()"));
        static auto get_Width = reinterpret_cast<int (*)()>(Il2cppUtils::il2cpp_resolve_icall("UnityEngine.Screen::get_width()"));

		static auto lastWidth = -1;
		static auto lastHeight = -1;

		const auto currWidth = get_Width();
		const auto currHeight = get_Height();

        if (lastWidth == -1) {
			lastWidth = currWidth;
			lastHeight = currHeight;
            return;
		}

		const bool lastIsPortrait = lastWidth < lastHeight;
		const bool currIsPortrait = currWidth < currHeight;
        if (lastIsPortrait == currIsPortrait) {
            lastWidth = currWidth;
            lastHeight = currHeight;
            return;
        }

		SetResolution(lastWidth, lastHeight, false);
		lastWidth = currWidth;
		lastHeight = currHeight;

		Log::DebugFmt("WindowManager_ApplyOrientationSettings: %d (%d, %d)\n", orientation, get_Width(), get_Height());
    }

    // DMM Only
    DEFINE_HOOK(void, AspectRatioHandler_NudgeWindow, (void* method)) {
		if (!GakumasLocal::Config::dmmUnlockSize) return AspectRatioHandler_NudgeWindow_Orig(method);
		// printf("AspectRatioHandler_NudgeWindow\n");
    }
#endif

    void UpdateSwingBreastBonesData(void* initializeData) {
        if (!Config::enableBreastParam) return;
        static auto CampusActorAnimationInitializeData_klass = Il2cppUtils::GetClass("campus-submodule.Runtime.dll", "ActorAnimation",
                                                                                     "CampusActorAnimationInitializeData");
        static auto ActorSwingBreastBone_klass = Il2cppUtils::GetClass("ActorAnimation.Runtime.dll", "ActorAnimation",
                                                                       "ActorSwingBreastBone");
        static auto LimitInfo_klass = Il2cppUtils::GetClass("ActorAnimation.Runtime.dll", "ActorAnimation",
                                                            "LimitInfo");

        static auto Data_swingBreastBones_field = CampusActorAnimationInitializeData_klass->Get<UnityResolve::Field>("swingBreastBones");
        static auto damping_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("damping");
        static auto stiffness_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("stiffness");
        static auto spring_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("spring");
        static auto pendulum_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("pendulum");
        static auto pendulumRange_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("pendulumRange");
        static auto average_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("average");
        static auto rootWeight_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("rootWeight");
        static auto useArmCorrection_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("useArmCorrection");
        static auto isDirty_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("<isDirty>k__BackingField");
        static auto leftBreast_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("leftBreast");
        static auto rightBreast_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("rightBreast");
        static auto leftBreastEnd_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("leftBreastEnd");
        static auto rightBreastEnd_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("rightBreastEnd");
        static auto limitInfo_field = ActorSwingBreastBone_klass->Get<UnityResolve::Field>("limitInfo");

        static auto limitInfo_useLimit_field = LimitInfo_klass->Get<UnityResolve::Field>("useLimit");
        static auto limitInfo_axisX_field = LimitInfo_klass->Get<UnityResolve::Field>("axisX");
        static auto limitInfo_axisY_field = LimitInfo_klass->Get<UnityResolve::Field>("axisY");
        static auto limitInfo_axisZ_field = LimitInfo_klass->Get<UnityResolve::Field>("axisZ");

        auto swingBreastBones = Il2cppUtils::ClassGetFieldValue
                <UnityResolve::UnityType::List<UnityResolve::UnityType::MonoBehaviour*>*>(initializeData, Data_swingBreastBones_field);

        auto boneArr = swingBreastBones->ToArray();
        for (int i = 0; i < boneArr->max_length; i++) {
            auto bone = boneArr->At(i);
            if (!bone) continue;

            auto damping = Il2cppUtils::ClassGetFieldValue<float>(bone, damping_field);
            auto stiffness = Il2cppUtils::ClassGetFieldValue<float>(bone, stiffness_field);
            auto spring = Il2cppUtils::ClassGetFieldValue<float>(bone, spring_field);
            auto pendulum = Il2cppUtils::ClassGetFieldValue<float>(bone, pendulum_field);
            auto pendulumRange = Il2cppUtils::ClassGetFieldValue<float>(bone, pendulumRange_field);
            auto average = Il2cppUtils::ClassGetFieldValue<float>(bone, average_field);
            auto rootWeight = Il2cppUtils::ClassGetFieldValue<float>(bone, rootWeight_field);
            auto useArmCorrection = Il2cppUtils::ClassGetFieldValue<bool>(bone, useArmCorrection_field);
            auto isDirty = Il2cppUtils::ClassGetFieldValue<bool>(bone, isDirty_field);

            auto limitInfo = Il2cppUtils::ClassGetFieldValue<void*>(bone, limitInfo_field);
            auto useLimit = Il2cppUtils::ClassGetFieldValue<int>(limitInfo, limitInfo_useLimit_field);

            if (Config::bUseScale) {
                auto leftBreast = Il2cppUtils::ClassGetFieldValue<UnityResolve::UnityType::Transform*>(bone, leftBreast_field);
                auto rightBreast = Il2cppUtils::ClassGetFieldValue<UnityResolve::UnityType::Transform*>(bone, rightBreast_field);
                auto leftBreastEnd = Il2cppUtils::ClassGetFieldValue<UnityResolve::UnityType::Transform*>(bone, leftBreastEnd_field);
                auto rightBreastEnd = Il2cppUtils::ClassGetFieldValue<UnityResolve::UnityType::Transform*>(bone, rightBreastEnd_field);

                const auto setScale = UnityResolve::UnityType::Vector3(Config::bScale, Config::bScale, Config::bScale);
                leftBreast->SetLocalScale(setScale);
                rightBreast->SetLocalScale(setScale);
                leftBreastEnd->SetLocalScale(setScale);
                rightBreastEnd->SetLocalScale(setScale);
            }

            Log::DebugFmt("orig bone: damping: %f, stiffness: %f, spring: %f, pendulum: %f, "
                          "pendulumRange: %f, average: %f, rootWeight: %f, useLimit: %d, useArmCorrection: %d, isDirty: %d",
                          damping, stiffness, spring, pendulum, pendulumRange, average, rootWeight, useLimit, useArmCorrection, isDirty);
            if (!Config::bUseLimit) {
                Il2cppUtils::ClassSetFieldValue(limitInfo, limitInfo_useLimit_field, 0);
            }
            else {
                Il2cppUtils::ClassSetFieldValue(limitInfo, limitInfo_useLimit_field, 1);
                auto axisX = Il2cppUtils::ClassGetFieldValue<UnityResolve::UnityType::Vector2Int>(limitInfo, limitInfo_axisX_field);
                auto axisY = Il2cppUtils::ClassGetFieldValue<UnityResolve::UnityType::Vector2Int>(limitInfo, limitInfo_axisY_field);
                auto axisZ = Il2cppUtils::ClassGetFieldValue<UnityResolve::UnityType::Vector2Int>(limitInfo, limitInfo_axisZ_field);
                axisX.m_X *= Config::bLimitXx;
                axisX.m_Y *= Config::bLimitXy;
                axisY.m_X *= Config::bLimitYx;
                axisY.m_Y *= Config::bLimitYy;
                axisZ.m_X *= Config::bLimitZx;
                axisZ.m_Y *= Config::bLimitZy;
                Il2cppUtils::ClassSetFieldValue(limitInfo, limitInfo_axisX_field, axisX);
                Il2cppUtils::ClassSetFieldValue(limitInfo, limitInfo_axisY_field, axisY);
                Il2cppUtils::ClassSetFieldValue(limitInfo, limitInfo_axisZ_field, axisZ);

            }

            Il2cppUtils::ClassSetFieldValue(bone, damping_field, Config::bDamping);
            Il2cppUtils::ClassSetFieldValue(bone, stiffness_field, Config::bStiffness);
            Il2cppUtils::ClassSetFieldValue(bone, spring_field, Config::bSpring);
            Il2cppUtils::ClassSetFieldValue(bone, pendulum_field, Config::bPendulum);
            Il2cppUtils::ClassSetFieldValue(bone, pendulumRange_field, Config::bPendulumRange);
            Il2cppUtils::ClassSetFieldValue(bone, average_field, Config::bAverage);
            Il2cppUtils::ClassSetFieldValue(bone, rootWeight_field, Config::bRootWeight);
            Il2cppUtils::ClassSetFieldValue(bone, useArmCorrection_field, Config::bUseArmCorrection);
            // Il2cppUtils::ClassSetFieldValue(bone, isDirty_field, Config::bIsDirty);
        }
        // Log::DebugFmt("\n");
    }

    DEFINE_HOOK(void, CampusActorAnimation_Setup, (void* self, void* rootTrans, void* initializeData)) {
        UpdateSwingBreastBonesData(initializeData);
        return CampusActorAnimation_Setup_Orig(self, rootTrans, initializeData);
    }

/*
    std::map<std::string, std::pair<uintptr_t, void*>> findByKeyHookAddress{};
    void* FindByKeyHooks(void* self, void* key, void* mtd) {
        auto self_klass = Il2cppUtils::get_class_from_instance(self);

        if (auto it = findByKeyHookAddress.find(self_klass->name); it != findByKeyHookAddress.end()) {
            Log::DebugFmt("FindByKeyHooks Call cache: %s, %p, %p", self_klass->name, it->second.first, it->second.second);
            return reinterpret_cast<decltype(FindByKeyHooks)*>(it->second.second)(self, key, mtd);
        }
        Log::DebugFmt("FindByKeyHooks not in cache: %s", self_klass->name);

        auto FindByKey_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(self_klass, "FindByKey", 1);
        for (auto& [k, v] : findByKeyHookAddress) {
            if (FindByKey_mtd->methodPointer == v.first) {
                findByKeyHookAddress.emplace(self_klass->name, std::make_pair(FindByKey_mtd->methodPointer, v.second));
                Log::DebugFmt("FindByKeyHooks add to cache: %s", self_klass->name);
                return reinterpret_cast<decltype(FindByKeyHooks)*>(v.second)(self, key, mtd);
            }
        }

        Log::ErrorFmt("FindByKeyHooks not found hook: %s", self_klass->name);
        return SHADOWHOOK_CALL_PREV(FindByKeyHooks, self, key, mtd);
    }

    static inline std::vector<void(*)(HookInstaller* hookInstaller)> g_registerMasterFindByKeyHookFuncs;

#define DEF_AND_ADD_MASTER_FINDBYKEY_HOOK(name)                                \
    using name##_FindByKey_Type = void* (*)(void* self, void* key, void* idx, void* mtd); \
    inline name##_FindByKey_Type name##_FindByKey_Addr = nullptr;              \
    inline void* name##_FindByKey_Orig = nullptr;                              \
    inline void* name##_FindByKey_Hook(void* self, void* key, void* idx, void* mtd) {     \
        auto result = reinterpret_cast<decltype(name##_FindByKey_Hook)*>(      \
            name##_FindByKey_Orig)(self, key, idx, mtd);                            \
        LocalizeFindByKey(result, self);                                       \
        return result;                                                         \
    }                                                                          \
    inline void name##_RegisterHook(HookInstaller* hookInstaller) {            \
        auto klass = Il2cppUtils::GetClass(                                    \
            "Assembly-CSharp.dll", "Campus.Common.Master", #name);             \
        auto mtd = Il2cppUtils::il2cpp_class_get_method_from_name(             \
            klass->address, "GetData", 2);                                   \
        ADD_HOOK(name##_FindByKey, mtd->methodPointer);                        \
    }                                                                          \
    struct name##_RegisterHookPusher {                                         \
        name##_RegisterHookPusher() {                                          \
            g_registerMasterFindByKeyHookFuncs.push_back(&name##_RegisterHook);\
        }                                                                      \
    } g_##name##_RegisterHookPusherInst;

    DEF_AND_ADD_MASTER_FINDBYKEY_HOOK(AchievementMaster)
    DEF_AND_ADD_MASTER_FINDBYKEY_HOOK(ProduceSkillMaster)
    DEF_AND_ADD_MASTER_FINDBYKEY_HOOK(FeatureLockMaster)
    DEF_AND_ADD_MASTER_FINDBYKEY_HOOK(ProduceCardMaster)

    // 安装 DEF_AND_ADD_MASTER_FINDBYKEY_HOOK 的 hook
    void InitMasterHooks(HookInstaller* hookInstaller) {
        for (auto& func : g_registerMasterFindByKeyHookFuncs) {
            func(hookInstaller);
        }
    }
*/

#ifdef GKMS_CAMERA_ONLY
    bool StartCameraInjectFunctions() {
        auto* installer = Plugin::GetInstance().GetHookInstaller();
        auto* module = GetModuleHandle("GameAssembly.dll");
        if (!installer || !module) return false;
        UnityResolve::Init(module, UnityResolve::Mode::Il2Cpp, Config::lazyInit);
        bool ready = true;
        auto acquire = [&](const char* name, void* target, void* hook, void** original) {
            if (!target || installer->InstallHook(target, hook, original) || !*original) {
                Log::ErrorFmt("Camera core failed to acquire %s at %p", name, target);
                ready = false;
                return false;
            }
            return true;
        };
#define CORE_HOOK(name, target) \
        acquire(#name, reinterpret_cast<void*>(target), reinterpret_cast<void*>(name##_Hook), reinterpret_cast<void**>(&name##_Orig))
#define CORE_WRITE(name, signature, kind) \
        if (void* address = reinterpret_cast<void*>(Il2cppUtils::il2cpp_resolve_icall(signature)); CORE_HOOK(name, address)) GkmsHosted::RecordCameraWriteTarget(kind, address)
#define CORE_RENDER(name, target, kind) \
        if (void* address = reinterpret_cast<void*>(target); CORE_HOOK(name, address)) GkmsHosted::RecordCameraRenderTarget(kind, address)
        CORE_WRITE(Unity_set_position_Injected, "UnityEngine.Transform::set_position_Injected(UnityEngine.Vector3&)", GAKULOCALIFY_CAMERA_WORLD_POSITION);
        CORE_WRITE(Unity_set_rotation_Injected, "UnityEngine.Transform::set_rotation_Injected(UnityEngine.Quaternion&)", GAKULOCALIFY_CAMERA_WORLD_ROTATION);
        CORE_WRITE(Unity_SetPositionAndRotation_Injected, "UnityEngine.Transform::SetPositionAndRotation_Injected(UnityEngine.Vector3&,UnityEngine.Quaternion&)", GAKULOCALIFY_CAMERA_WORLD_POSE);
        CORE_WRITE(Unity_set_localPosition_Injected, "UnityEngine.Transform::set_localPosition_Injected(UnityEngine.Vector3&)", GAKULOCALIFY_CAMERA_LOCAL_POSITION);
        CORE_RENDER(Camera_get_main, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine", "Camera", "get_main"), GAKULOCALIFY_CAMERA_RENDER_MAIN);
        CORE_RENDER(CinemachineBrain_PushStateToUnityCamera, Il2cppUtils::GetMethodPointer("Cinemachine.dll", "Cinemachine", "CinemachineBrain", "PushStateToUnityCamera"), GAKULOCALIFY_CAMERA_RENDER_PUSH);
        CORE_RENDER(EndCameraRendering, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "RenderPipeline", "EndCameraRendering"), GAKULOCALIFY_CAMERA_RENDER_END);
        CORE_HOOK(Component_get_transform, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine", "Component", "get_transform"));
        CORE_HOOK(Unity_get_fieldOfView, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine", "Camera", "get_fieldOfView"));
        CORE_HOOK(Unity_set_fieldOfView, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine", "Camera", "set_fieldOfView"));
        CORE_HOOK(VLDOF_IsActive, Il2cppUtils::GetMethodPointer("Unity.RenderPipelines.Universal.Runtime.dll", "VL.Rendering", "VLDOF", "IsActive"));
#undef CORE_RENDER
#undef CORE_WRITE
#undef CORE_HOOK
        if (!GkmsHosted::RegisterActorEntryBefore("gakuactors.camera-follow", &HookMain::HostedActorEntryBefore)) ready = false;
        return ready;
    }
#endif

    void StartInjectFunctions() {
        const auto hookInstaller = Plugin::GetInstance().GetHookInstaller();
#ifdef GKMS_HOSTED
        const auto injectionStarted = std::chrono::steady_clock::now();
        auto stageStarted = injectionStarted;
        const auto logStartupStage = [&](const char* stage) {
            const auto now = std::chrono::steady_clock::now();
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - stageStarted).count();
            const auto total = std::chrono::duration_cast<std::chrono::milliseconds>(now - injectionStarted).count();
            Log::InfoFmt("[StartupTiming] %s elapsed_ms=%lld total_ms=%lld uptime_ms=%llu thread=%lu",
                stage, static_cast<long long>(elapsed), static_cast<long long>(total),
                GkmsHosted::ProcessUptimeMs(), GetCurrentThreadId());
            stageStarted = now;
        };
        Log::InfoFmt("[StartupTiming] UnityResolve.Init begin uptime_ms=%llu thread=%lu",
            GkmsHosted::ProcessUptimeMs(), GetCurrentThreadId());
#endif

#ifdef GKMS_WINDOWS
        auto il2cpp_module = GetModuleHandle("GameAssembly.dll");
        if (!il2cpp_module) {
            Log::ErrorFmt("GameAssembly.dll not loaded.");
        }
        UnityResolve::Init(il2cpp_module, UnityResolve::Mode::Il2Cpp, Config::lazyInit);
        GakumasLocal::WinHooks::Keyboard::InstallWndProcHook();
#else
        UnityResolve::Init(xdl_open(hookInstaller->m_il2cppLibraryPath.c_str(), RTLD_NOW),
            UnityResolve::Mode::Il2Cpp, Config::lazyInit);
#endif
#ifdef GKMS_HOSTED
        logStartupStage("UnityResolve.Init complete");
        Log::InfoFmt("[StartupTiming] first UI assemblies available core=%d uimodule=%d tmp=%d i18n=%d ui=%d uptime_ms=%llu thread=%lu",
            UnityResolve::Get("UnityEngine.CoreModule.dll") != nullptr,
            UnityResolve::Get("UnityEngine.UIModule.dll") != nullptr,
            UnityResolve::Get("Unity.TextMeshPro.dll") != nullptr,
            UnityResolve::Get("quaunity-ui.Runtime.dll") != nullptr,
            UnityResolve::Get("UnityEngine.UI.dll") != nullptr,
            GkmsHosted::ProcessUptimeMs(), GetCurrentThreadId());
#else
        HomeVoiceSubtitle::Install(hookInstaller);
#endif

        // Texture replacement is currently isolated to CanvasRenderer.SetTexture.
        //
        // Unity 6 compatibility warning:
        // The resolver helpers below may return either a native icall address or
        // a managed IL2CPP methodPointer fallback. These two targets do not share
        // the same ABI: a managed methodPointer normally has a trailing MethodInfo*
        // argument, while the current hook declarations use the icall-style
        // signatures. Do not simply uncomment these ADD_HOOK calls on Unity 6.
        // Before restoring them, either:
        //   1. make each resolver return only a verified icall address; or
        //   2. return ABI metadata and install a separate managed hook signature
        //      that preserves and forwards the trailing MethodInfo* argument.
        // ADD_HOOK(AssetBundle_LoadAsset, ResolveAssetBundleLoadAssetHookAddress());
        // ADD_HOOK(AssetBundle_LoadAssetAsync, ResolveAssetBundleLoadAssetAsyncHookAddress());
        // ADD_HOOK(AssetBundleRequest_GetResult, ResolveAssetBundleRequestResultHookAddress());
        // ADD_HOOK(AssetBundleRequest_get_asset, ResolveAssetBundleRequestAssetHookAddress());
        // ADD_HOOK(AssetBundleRequest_get_allAssets, ResolveAssetBundleRequestAllAssetsHookAddress());
        // ADD_HOOK(Resources_Load, ResolveResourcesLoadHookAddress());
        // ADD_HOOK(Sprite_get_texture, ResolveSpriteGetTextureHookAddress());
        // ADD_HOOK(Image_set_sprite, Il2cppUtils::GetMethodPointer("UnityEngine.UI.dll", "UnityEngine.UI", "Image", "set_sprite"));
        // ADD_HOOK(Image_set_overrideSprite, Il2cppUtils::GetMethodPointer("UnityEngine.UI.dll", "UnityEngine.UI", "Image", "set_overrideSprite"));
#ifdef GKMS_HOSTED
        // acquire enables the detour synchronously. Only its successful return
        // proves installation; an original pointer alone does not.
        const auto textureTarget = Il2cppUtils::GetMethodPointer("UnityEngine.UIModule.dll", "UnityEngine",
            "CanvasRenderer", "SetTexture", {"UnityEngine.Texture"});
        CanvasRenderer_SetTexture_Addr = reinterpret_cast<CanvasRenderer_SetTexture_Type>(textureTarget);
        if (!textureTarget) {
            Log::Error("Hook failed: CanvasRenderer_SetTexture is NULL");
        } else if (void* failure = hookInstaller->InstallHook(textureTarget,
            reinterpret_cast<void*>(CanvasRenderer_SetTexture_Hook),
            reinterpret_cast<void**>(&CanvasRenderer_SetTexture_Orig))) {
            LOG_HOOK_FAILURE("CanvasRenderer_SetTexture", textureTarget, failure);
        } else {
            hookedStubs.emplace(nullptr);
            Log::InfoFmt("[StartupTiming] CanvasRenderer.SetTexture hook installed uptime_ms=%llu thread=%lu target=%p",
                GkmsHosted::ProcessUptimeMs(), GetCurrentThreadId(), textureTarget);
        }
        if (Config::lazyInit) UnityResolveProgress::classProgress.current++;
#else
        ADD_HOOK(CanvasRenderer_SetTexture, Il2cppUtils::GetMethodPointer("UnityEngine.UIModule.dll", "UnityEngine", "CanvasRenderer", "SetTexture", {"UnityEngine.Texture"}));
#endif
        // ADD_HOOK(SpriteRenderer_set_sprite, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine", "SpriteRenderer", "set_sprite"));

        ADD_HOOK(I18nHelper_SetUpI18n, Il2cppUtils::GetMethodPointer("quaunity-ui.Runtime.dll", "Qua.UI",
                                                                     "I18nHelper", "SetUpI18n"));
        ADD_HOOK(I18nHelper_SetValue, Il2cppUtils::GetMethodPointer("quaunity-ui.Runtime.dll", "Qua.UI",
                                                                     "I18n", "SetValue"));

        //ADD_HOOK(UI_I18n_GetOrDefault, Il2cppUtils::GetMethodPointer("quaunity-ui.Runtime.dll", "Qua.UI",
        //                                                             "I18n", "GetOrDefault"));

        ADD_HOOK(TextMeshProUGUI_Awake, Il2cppUtils::GetMethodPointer("Unity.TextMeshPro.dll", "TMPro",
                                                                      "TextMeshProUGUI", "Awake"));

        ADD_HOOK(TMP_Text_set_text, Il2cppUtils::GetMethodPointer("Unity.TextMeshPro.dll", "TMPro",
                                                                  "TMP_Text", "set_text"));
        ADD_HOOK(TMP_Text_SetText_1, Il2cppUtils::GetMethodPointer("Unity.TextMeshPro.dll", "TMPro",
                                                                  "TMP_Text", "SetText",
                                                                  {"System.String"}));
        ADD_HOOK(TMP_Text_PopulateTextBackingArray, Il2cppUtils::GetMethodPointer("Unity.TextMeshPro.dll", "TMPro",
                                                                  "TMP_Text", "PopulateTextBackingArray",
                                                                  {"System.String", "System.Int32", "System.Int32"}));
        ADD_HOOK(TMP_Text_SetText_2, Il2cppUtils::GetMethodPointer("Unity.TextMeshPro.dll", "TMPro",
            "TMP_Text", "SetText",
            { "System.String", "System.Boolean" }));

        ADD_HOOK(TextField_set_value, Il2cppUtils::GetMethodPointer("UnityEngine.UIElementsModule.dll", "UnityEngine.UIElements",
                                                                  "TextField", "set_value"));

        // Legacy UnityEngine.UI.Text hook
        {
            auto uiTextPtr = Il2cppUtils::GetMethodPointer("UnityEngine.UI.dll", "UnityEngine.UI",
                                                           "Text", "set_text");
            if (uiTextPtr) {
                ADD_HOOK(UIText_set_text, uiTextPtr);
            }
            else {
                Log::InfoFmt("UIText_set_text: method not found, legacy UI.Text hook skipped.");
            }
        }

        ADD_HOOK(TMP_Text_SetCharArray, Il2cppUtils::GetMethodPointer("Unity.TextMeshPro.dll", "TMPro",
            "TMP_Text", "SetCharArray", {"System.Char[]", "System.Int32", "System.Int32"}));
#ifdef GKMS_HOSTED
        logStartupStage("first UI hooks attempted");
        // Home subtitles need neither the title textures nor text detours.
        // Install the first-scene hooks before its file parse and 14 hook
        // acquisitions, which otherwise delay every first UI interception.
        HomeVoiceSubtitle::Install(hookInstaller);
        logStartupStage("HomeVoice install complete");
#endif
        /* SQL 查询相关函数，不好用
        // 下面是 byte[] u8 string 转 std::string 的例子
        auto query = reinterpret_cast<UnityResolve::UnityType::Array<UnityResolve::UnityType::Byte>*>(mtd);
        auto data_ptr = reinterpret_cast<std::uint8_t*>(query->GetData());
        std::string qS(data_ptr, data_ptr + lastLength);

        ADD_HOOK(PreparedStatement_ExecuteQuery, Il2cppUtils::GetMethodPointer("quaunity-master-manager.Runtime.dll", "Qua.Master.SQLite",
                                                                               "PreparedStatement", "ExecuteQuery", {"System.String"}));
        ADD_HOOK(PreparedStatement_ExecuteQuery_u8, Il2cppUtils::GetMethodPointer("quaunity-master-manager.Runtime.dll", "Qua.Master.SQLite",
                                                                                  "PreparedStatement", "ExecuteQuery", {"*", "*"}));
        ADD_HOOK(PreparedStatement_FinalizeStatement, Il2cppUtils::GetMethodPointer("quaunity-master-manager.Runtime.dll", "Qua.Master.SQLite",
                                                                                  "PreparedStatement", "FinalizeStatement"));
       */

        // ADD_HOOK(EffectGroup_ctor, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Common.Proto.Client.Master",
        //                                                          "EffectGroup", ".ctor"));

        ADD_HOOK(MessageExtensions_MergeFrom, Il2cppUtils::GetMethodPointer("Google.Protobuf.dll", "Google.Protobuf",
                                                                            "MessageExtensions", "MergeFrom", {"Google.Protobuf.IMessage", "System.ReadOnlySpan<System.Byte>", "System.Boolean", "Google.Protobuf.ExtensionRegistry"}));
#ifdef GKMS_WINDOWS
        const auto authRequestCtor = Il2cppUtils::GetMethod(
            "Assembly-CSharp.dll", "Campus.Common.Proto.Client.Api", "AuthLoginRequest", ".ctor");
        const auto authRequestCtorAddress = authRequestCtor && authRequestCtor->args.empty()
            ? authRequestCtor->function : nullptr;
        ADD_HOOK(AuthLoginRequest_ctor, authRequestCtorAddress);
#endif

        ADD_HOOK(ExamExtensions_ExchangeSpToNormal,
                 Il2cppUtils::GetMethodPointer(
                     "Assembly-CSharp.dll", "Campus.InGame", "ExamExtensions",
                     "ExchangeSpToNormal",
                     { "Campus.Common.Proto.Client.Enums.ProduceStepType" }));

        ADD_HOOK(ExamCardData_get_ProduceCardSkinId,
                 Il2cppUtils::GetMethodPointer(
                     "Assembly-CSharp.dll", "Campus.InGame.Card", "ExamCardData",
                     "get_ProduceCardSkinId"));

        /* // 此 block 为 MasterBase 相关的 hook，后来发现它们最后都会调用 MessageExtensions.MergeFrom 进行构造，遂停用。现留档以备用
        // ADD_HOOK(MasterBase_GetAll, Il2cppUtils::GetMethodPointer("quaunity-master-manager.Runtime.dll", "Qua.Master",
        //                                                          "MasterBase`2", "GetAll", {"*", "*", "*", "*", "*"}));

        // 安装 DEF_AND_ADD_MASTER_FINDBYKEY_HOOK 的 hook
        InitMasterHooks(hookInstaller);

        auto AchievementMaster_klass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.Common.Master", "AchievementMaster");
        auto AchievementMaster_GetAll_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(AchievementMaster_klass->address, "GetAll", 5);
        // auto AchievementMaster_FindByKey_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(AchievementMaster_klass->address, "FindByKey", 1);
        // Log::DebugFmt("AchievementMaster_GetAll_mtd at %p", AchievementMaster_GetAll_mtd);
        ADD_HOOK(MasterBase_GetAll, AchievementMaster_GetAll_mtd->methodPointer);
        */

        ADD_HOOK(OctoCaching_GetResourceFileName, Il2cppUtils::GetMethodPointer("Octo.dll", "Octo.Caching",
                                                                     "OctoCaching", "GetResourceFileName"));

        ADD_HOOK(OctoResourceLoader_LoadFromCacheOrDownload,
                 Il2cppUtils::GetMethodPointer("Octo.dll", "Octo.Loader",
                                               "OctoResourceLoader", "LoadFromCacheOrDownload",
                                               {"System.String", "System.Action<System.String,Octo.LoadError>", "Octo.OnDownloadProgress"}));

        ADD_HOOK(OnDownloadProgress_Invoke,
                 Il2cppUtils::GetMethodPointer("Octo.dll", "Octo",
                                               "OnDownloadProgress", "Invoke"));

        /*
        auto UserDataManager_klass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.Common.User",
                                                           "UserDataManager");
        if (UserDataManager_klass) {
            auto UserDataManagerBase_klass = UnityResolve::Invoke<Il2cppUtils::Il2CppClassHead*>("il2cpp_class_get_parent", UserDataManager_klass->address);
            if (UserDataManagerBase_klass) {
                auto get_userIdolCardSkinList_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(UserDataManagerBase_klass, "get__userIdolCardSkinList", 0);
                if (get_userIdolCardSkinList_mtd) {
                    ADD_HOOK(UserDataManagerBase_get__userIdolCardSkinList, get_userIdolCardSkinList_mtd->methodPointer);
                }
                auto get_userCostumeList_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(UserDataManagerBase_klass, "get__userCostumeList", 0);
                if (get_userCostumeList_mtd) {
                    ADD_HOOK(UserDataManagerBase_get__userCostumeList, get_userCostumeList_mtd->methodPointer);
                }
                auto get_userCostumeHeadList_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(UserDataManagerBase_klass, "get__userCostumeHeadList", 0);
                if (get_userCostumeHeadList_mtd) {
                    ADD_HOOK(UserDataManagerBase_get__userCostumeHeadList, get_userCostumeHeadList_mtd->methodPointer);
                }
            }
        }*/

        auto UserIdolCardSkinCollection_klass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.Common.User",
                                                                      "UserIdolCardSkinCollection");
        auto UserIdolCardSkinCollection_Exists_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(UserIdolCardSkinCollection_klass->address, "Exists", 1);
        if (UserIdolCardSkinCollection_Exists_mtd) {
            ADD_HOOK(UserIdolCardSkinCollection_Exists, UserIdolCardSkinCollection_Exists_mtd->methodPointer);
        }
        ADD_HOOK(MeishiBasePIdolTabPageModel_ctor, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.OutGame",
            "MeishiBasePIdolTabPageModel", ".ctor"));

        auto UserCostumeCollection_klass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.Common.User",
                                                                      "UserCostumeCollection");
        auto UserCostumeCollection_FindBy_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(
                UserCostumeCollection_klass->address, "FindBy", 1);
        if (UserCostumeCollection_FindBy_mtd) {
            ADD_HOOK(UserCostumeCollection_FindBy, UserCostumeCollection_FindBy_mtd->methodPointer);
        }

        auto UserCostumeCollection_GetAll_mtd = Il2cppUtils::il2cpp_class_get_method_from_name(
                UserCostumeCollection_klass->address, "GetAll", 0);
        if (UserCostumeCollection_GetAll_mtd) {
            ADD_HOOK(UserDataCollection_GetAll, UserCostumeCollection_GetAll_mtd->methodPointer);
        }

        ADD_HOOK(PhotographyCostumeSettingListItemModel_get_IsDisabled,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Photography",
                                               "PhotographyCostumeSettingListItemModel", "get_IsDisabled"));
        ADD_HOOK(PhotographyCostumeSettingData_GetCostumes,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Photography",
                                               "PhotographyCostumeSettingData", "GetCostumes"));
        ADD_HOOK(PhotographyCostumeSettingData_GetCostumeHeads,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Photography",
                                               "PhotographyCostumeSettingData", "GetCostumeHeads"));

        // 双端
        ADD_HOOK(PictureBookLiveThumbnailView_SetReleaseDataAsync,
            GetMethodPointerByArgCount("Assembly-CSharp.dll", "Campus.OutGame.PictureBook",
                "PictureBookLiveThumbnailView", "SetReleaseDataAsync", 6));
        ADD_HOOK(PictureBookLiveThumbnailView_SetUnReleaseDataAsync,
            GetMethodPointerByArgCount("Assembly-CSharp.dll", "Campus.OutGame.PictureBook",
                "PictureBookLiveThumbnailView", "SetUnReleaseDataAsync", 4));

        ADD_HOOK(PictureBookWindowPresenter_GetLiveMusics,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.OutGame",
                                               "PictureBookWindowPresenter", "GetLiveMusics"));

#ifdef GKMS_WINDOWS
        // 跳过切歌Loading，安卓端会崩溃
        // Disabled after game updates because this async method signature is update-sensitive.
        // ADD_HOOK(Produce_ViewPictureBookLiveAsync,
        //     Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "",
        //         "Produce", "ViewPictureBookLiveAsync"));
#endif
        // ADD_HOOK(PictureBookLiveSelectScreenModel_ctor,
        //          Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.OutGame",
        //                                        "PictureBookLiveSelectScreenModel", ".ctor"));

        // ADD_HOOK(PictureBookLiveSelectScreenPresenter_MoveLiveScene,
        //          Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.OutGame",
        //                                        "PictureBookLiveSelectScreenPresenter", "MoveLiveScene"));

        // 双端
        ADD_HOOK(LiveSceneModel_set_IsLyricsActive,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Live",
                                               "LiveSceneModel", "set_IsLyricsActive"));

        ADD_HOOK(LiveScenePresenter_SetLyricsActive,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Live",
                                               "LiveScenePresenter", "SetLyricsActive", { "*" }));

        ADD_HOOK(LiveSceneContentView_SetLyricsTextActive,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Live",
                                               "LiveSceneContentView", "SetLyricsTextActive", { "*" }));

        ADD_HOOK(LiveUtility_AutoPhotoCountTypeValues,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Live",
                                               "LiveUtility", "AutoPhotoCountTypeValues"));
        ADD_HOOK(LiveUtility_GetAutoPhotoLimitCount,
                 Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Live",
                                               "LiveUtility", "GetAutoPhotoLimitCount"));

        // ADD_HOOK(PictureBookLiveSelectScreenPresenter_OnSelectMusic,
        //     Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.OutGame",
        //         "PictureBookLiveSelectScreenPresenter", "OnSelectMusicAsync"));

        ADD_HOOK(VLDOF_IsActive,
                 Il2cppUtils::GetMethodPointer("Unity.RenderPipelines.Universal.Runtime.dll", "VL.Rendering",
                                               "VLDOF", "IsActive"));

        ADD_HOOK(CampusQualityManager_ApplySetting,
                 Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Common",
                                               "CampusQualityManager", "ApplySetting"));

        ADD_HOOK(UIManager_UpdateRenderTarget,
                 Il2cppUtils::GetMethodPointer("ADV.Runtime.dll", "Campus.ADV",
                                               "UIManager", "UpdateRenderTarget"));
        ADD_HOOK(VLSRPCameraController_UpdateRenderTarget,
                 Il2cppUtils::GetMethodPointer("vl-unity.Runtime.dll", "VL.Rendering",
                                               "VLSRPCameraController", "UpdateRenderTarget",
                                               {"*", "*", "*"}));

        ADD_HOOK(VLUtility_GetLimitedResolution,
                 Il2cppUtils::GetMethodPointer("vl-unity.Runtime.dll", "VL",
                                               "VLUtility", "GetLimitedResolution",
                                               {"*", "*", "*", "*", "*", "*"}));

        ADD_HOOK(CampusActorModelParts_OnRegisterBone,
                 Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Common",
                                               "CampusActorModelParts", "OnRegisterBone"));
#ifdef GKMS_HOSTED
        // Shared entry: the loader's detour calls the original exactly once and
        // runs this in its before phase. Acquiring the address here would either
        // conflict or steal the actor update from other hosted plugins.
        GkmsHosted::RegisterActorEntryBefore("localify.actor-lateupdate",
            &HookMain::HostedActorEntryBefore);
#else
        ADD_HOOK(CampusActorController_LateUpdate,
                 Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Common",
                                               "CampusActorController", "LateUpdate"));
#endif

        PurchaseGuard::Install(*hookInstaller);
        ADD_HOOK(PlatformInformation_get_IsAndroid, Il2cppUtils::GetMethodPointer("Firebase.Platform.dll", "Firebase.Platform",
                                                                         "PlatformInformation", "get_IsAndroid"));
        ADD_HOOK(PlatformInformation_get_IsIOS, Il2cppUtils::GetMethodPointer("Firebase.Platform.dll", "Firebase.Platform",
                                                                                  "PlatformInformation", "get_IsIOS"));

        auto api_klass = Il2cppUtils::GetClass("Assembly-CSharp.dll", "Campus.Common.Network", "Api");
        if (api_klass) {
            // Qua.Network.ApiBase
            auto api_parent = UnityResolve::Invoke<Il2cppUtils::Il2CppClassHead*>("il2cpp_class_get_parent", api_klass->address);
            if (api_parent) {
                // Log::DebugFmt("api_parent at %p, name: %s::%s", api_parent, api_parent->namespaze, api_parent->name);
                ADD_HOOK(ApiBase_GetPlatformString, Il2cppUtils::il2cpp_class_get_method_pointer_from_name(api_parent, "GetPlatformString", 0));
                ADD_HOOK(ApiBase_ctor, Il2cppUtils::il2cpp_class_get_method_pointer_from_name(api_parent, ".ctor", 0));
                ADD_HOOK(ApiBase_get_Instance, Il2cppUtils::il2cpp_class_get_method_pointer_from_name(api_parent, "get_Instance", 0));
            }
        }

        /*
        static auto CampusActorController_klass = Il2cppUtils::GetClass("campus-submodule.Runtime.dll",
                                                                        "Campus.Common", "CampusActorController");
        for (const auto& i : CampusActorController_klass->methods) {
            Log::DebugFmt("CampusActorController.%s at %p", i->name.c_str(), i->function);
        }*/

        ADD_HOOK(CampusActorAnimation_Setup,
                 Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Common",
                                               "CampusActorAnimation", "Setup"));

        ADD_HOOK(CampusQualityManager_set_TargetFrameRate,
                 Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Common",
                                               "CampusQualityManager", "set_TargetFrameRate"));

        // Unity 6 no longer exposes these two methods through the old icall
        // names in this player. Resolve their managed IL2CPP methodPointer
        // through GetMethod() and use hook signatures with a trailing MethodInfo*.
        const auto Internal_LogException_Method = Il2cppUtils::GetMethod(
            "UnityEngine.CoreModule.dll",
            "UnityEngine",
            "DebugLogHandler",
            "Internal_LogException",
            { "System.Exception", "UnityEngine.Object" }
        );
        ADD_HOOK(
            Internal_LogException,
            Internal_LogException_Method
                ? Internal_LogException_Method->function
                : nullptr
        );

        const auto Internal_Log_Method = Il2cppUtils::GetMethod(
            "UnityEngine.CoreModule.dll",
            "UnityEngine",
            "DebugLogHandler",
            "Internal_Log",
            {
                "UnityEngine.LogType",
                "UnityEngine.LogOption",
                "System.String",
                "UnityEngine.Object"
            }
        );
        ADD_HOOK(
            Internal_Log,
            Internal_Log_Method
                ? Internal_Log_Method->function
                : nullptr
        );

        // 双端
        ADD_HOOK(InternalSetOrientationAsync,
            Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Common",
                "ScreenOrientationControllerBase", "InternalSetOrientationAsync"));

#ifdef GKMS_HOSTED
        // These exact targets remain Localify's exclusive leases. Publish a
        // target only on successful acquire; an enable failure may still have
        // returned an original pointer, so that pointer alone is not evidence.
        const auto addCameraWrite = [&](uint32_t kind, const char* name, void* target,
                                        void* detour, void** original) {
            if (!target) {
                Log::ErrorFmt("Hook failed: %s is NULL", name);
            } else if (void* failure = hookInstaller->InstallHook(target, detour, original)) {
                LOG_HOOK_FAILURE(name, target, failure);
            } else {
                GkmsHosted::RecordCameraWriteTarget(kind, target);
                Log::InfoFmt("ADD_HOOK: %s at %p (camera write-after provider)", name, target);
            }
            if (Config::lazyInit) UnityResolveProgress::classProgress.current++;
        };
#define ADD_CAMERA_WRITE(name, signature, kind) \
        name##_Addr = reinterpret_cast<name##_Type>(Il2cppUtils::il2cpp_resolve_icall(signature)); \
        addCameraWrite(kind, #name, reinterpret_cast<void*>(name##_Addr), \
            reinterpret_cast<void*>(name##_Hook), reinterpret_cast<void**>(&name##_Orig))
        ADD_CAMERA_WRITE(Unity_set_position_Injected,
            "UnityEngine.Transform::set_position_Injected(UnityEngine.Vector3&)",
            GAKULOCALIFY_CAMERA_WORLD_POSITION);
        ADD_CAMERA_WRITE(Unity_set_rotation_Injected,
            "UnityEngine.Transform::set_rotation_Injected(UnityEngine.Quaternion&)",
            GAKULOCALIFY_CAMERA_WORLD_ROTATION);
        ADD_CAMERA_WRITE(Unity_SetPositionAndRotation_Injected,
            "UnityEngine.Transform::SetPositionAndRotation_Injected(UnityEngine.Vector3&,UnityEngine.Quaternion&)",
            GAKULOCALIFY_CAMERA_WORLD_POSE);
        ADD_CAMERA_WRITE(Unity_set_localPosition_Injected,
            "UnityEngine.Transform::set_localPosition_Injected(UnityEngine.Vector3&)",
            GAKULOCALIFY_CAMERA_LOCAL_POSITION);
#undef ADD_CAMERA_WRITE
#else
        ADD_HOOK(Unity_set_position_Injected, Il2cppUtils::il2cpp_resolve_icall(
                "UnityEngine.Transform::set_position_Injected(UnityEngine.Vector3&)"));
        ADD_HOOK(Unity_set_rotation_Injected, Il2cppUtils::il2cpp_resolve_icall(
                "UnityEngine.Transform::set_rotation_Injected(UnityEngine.Quaternion&)"));
        ADD_HOOK(Unity_SetPositionAndRotation_Injected, Il2cppUtils::il2cpp_resolve_icall(
                "UnityEngine.Transform::SetPositionAndRotation_Injected(UnityEngine.Vector3&,UnityEngine.Quaternion&)"));
        ADD_HOOK(Unity_set_localPosition_Injected, Il2cppUtils::il2cpp_resolve_icall(
                "UnityEngine.Transform::set_localPosition_Injected(UnityEngine.Vector3&)"));
#endif
#ifdef GKMS_HOSTED
        const auto addCameraRender = [&](uint32_t kind, const char* name, void* target,
                                         void* detour, void** original) {
            if (!target) {
                Log::ErrorFmt("Hook failed: %s is NULL", name);
            } else if (void* failure = hookInstaller->InstallHook(target, detour, original)) {
                LOG_HOOK_FAILURE(name, target, failure);
            } else {
                GkmsHosted::RecordCameraRenderTarget(kind, target);
                Log::InfoFmt("ADD_HOOK: %s at %p (camera-render provider)", name, target);
            }
            if (Config::lazyInit) UnityResolveProgress::classProgress.current++;
        };
#define ADD_CAMERA_RENDER(name, target, kind) \
        name##_Addr = reinterpret_cast<name##_Type>(target); \
        addCameraRender(kind, #name, reinterpret_cast<void*>(name##_Addr), \
            reinterpret_cast<void*>(name##_Hook), reinterpret_cast<void**>(&name##_Orig))
        ADD_CAMERA_RENDER(Camera_get_main, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine",
            "Camera", "get_main"), GAKULOCALIFY_CAMERA_RENDER_MAIN);
        ADD_CAMERA_RENDER(CinemachineBrain_PushStateToUnityCamera,
            Il2cppUtils::GetMethodPointer("Cinemachine.dll", "Cinemachine",
                "CinemachineBrain", "PushStateToUnityCamera"), GAKULOCALIFY_CAMERA_RENDER_PUSH);
#else
        ADD_HOOK(Camera_get_main, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine",
                                                                "Camera", "get_main"));
        ADD_HOOK(CinemachineBrain_PushStateToUnityCamera,
                 Il2cppUtils::GetMethodPointer("Cinemachine.dll", "Cinemachine",
                                               "CinemachineBrain", "PushStateToUnityCamera"));
#endif
        ADD_HOOK(Component_get_transform, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine",
                                                                        "Component", "get_transform"));
        ADD_HOOK(Unity_get_fieldOfView, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine",
                                                                      "Camera", "get_fieldOfView"));
        ADD_HOOK(Unity_set_fieldOfView, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine",
                                                                      "Camera", "set_fieldOfView"));
        ADD_HOOK(Unity_set_targetFrameRate, Il2cppUtils::il2cpp_resolve_icall(
                "UnityEngine.Application::set_targetFrameRate(System.Int32)"));
#ifdef GKMS_HOSTED
        ADD_CAMERA_RENDER(EndCameraRendering,
            Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine.Rendering",
                "RenderPipeline", "EndCameraRendering"), GAKULOCALIFY_CAMERA_RENDER_END);
#undef ADD_CAMERA_RENDER
#else
        ADD_HOOK(EndCameraRendering, Il2cppUtils::GetMethodPointer("UnityEngine.CoreModule.dll", "UnityEngine.Rendering",
                                                                     "RenderPipeline", "EndCameraRendering"));
#endif

#ifdef GKMS_WINDOWS
        ADD_HOOK(LiveScenePanoramaContentPresenter_Initialize, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Live",
            "LiveScenePanoramaContentPresenter", "Initialize"));
        ADD_HOOK(Photography3DPresenter_get_IsGyroSupported, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Photography",
            "Photography3DPresenter", "get_IsGyroSupported"));
        GyroIcall::Install();
        ADD_HOOK(LivePanoramaCameraManager_LateUpdate, Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Live",
            "LivePanoramaCameraManager", "LateUpdate"));
        ADD_HOOK(CampusGyroController_ctor, Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Common",
            "CampusGyroController", ".ctor"));
        ADD_HOOK(PhotographyActivityController_Initialize, Il2cppUtils::GetMethodPointer("campus-submodule.Runtime.dll", "Campus.Photography",
            "PhotographyActivityController", "Initialize"));

        ADD_HOOK(WindowHandle_SetWindowLong, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Common.StandAloneWindow",
            "WindowHandle", "SetWindowLong"));
        //ADD_HOOK(WindowHandle_SetWindowLong32, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Common.StandAloneWindow",
        //    "WindowHandle", "SetWindowLong32"));
        //ADD_HOOK(WindowHandle_SetWindowLongPtr64, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Common.StandAloneWindow",
        //    "WindowHandle", "SetWindowLongPtr64"));
        //ADD_HOOK(WindowSizeUtility_RestoreWindowSize, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Common.StandAloneWindow",
        //    "WindowSizeUtility", "RestoreWindowSize"));
        ADD_HOOK(WindowManager_ApplyOrientationSettings, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Common.StandAloneWindow",
            "WindowManager", "ApplyOrientationSettings"));
        ADD_HOOK(AspectRatioHandler_NudgeWindow, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Common.StandAloneWindow",
            "AspectRatioHandler", "NudgeWindow"));
        //ADD_HOOK(AspectRatioHandler_WindowProc, Il2cppUtils::GetMethodPointer("Assembly-CSharp.dll", "Campus.Common.StandAloneWindow",
        //    "AspectRatioHandler", "WindowProc"));

        if (GakumasLocal::Config::dmmUnlockSize) {
            std::thread([]() {
                std::this_thread::sleep_for(std::chrono::seconds(3));

                const auto currentProcessId = GetCurrentProcessId();
                HWND hWnd = nullptr;
                HWND candidate = nullptr;

                while ((candidate = FindWindowExW(
                            nullptr,
                            candidate,
                            L"UnityWndClass",
                            nullptr
                        )) != nullptr) {
                    DWORD windowProcessId = 0;
                    GetWindowThreadProcessId(
                        candidate,
                        &windowProcessId
                    );

                    if (windowProcessId == currentProcessId) {
                        hWnd = candidate;
                        break;
                    }
                }

                if (!hWnd) {
                    Log::Error(
                        "DMM unlock size failed: Unity window not found."
                    );
                    return;
                }

                SetLastError(ERROR_SUCCESS);

                auto style = GetWindowLongPtrW(
                    hWnd,
                    GWL_STYLE
                );

                if (style == 0 &&
                    GetLastError() != ERROR_SUCCESS) {
                    Log::ErrorFmt(
                        "DMM unlock size failed: "
                        "GetWindowLongPtrW error=%lu",
                        GetLastError()
                    );
                    return;
                }

                style |= WS_THICKFRAME |
                         WS_MAXIMIZEBOX;

                SetLastError(ERROR_SUCCESS);

                const auto previousStyle =
                    SetWindowLongPtrW(
                        hWnd,
                        GWL_STYLE,
                        style
                    );

                if (previousStyle == 0 &&
                    GetLastError() != ERROR_SUCCESS) {
                    Log::ErrorFmt(
                        "DMM unlock size failed: "
                        "SetWindowLongPtrW error=%lu",
                        GetLastError()
                    );
                    return;
                }

                if (!SetWindowPos(
                        hWnd,
                        nullptr,
                        0,
                        0,
                        0,
                        0,
                        SWP_NOMOVE |
                        SWP_NOSIZE |
                        SWP_NOZORDER |
                        SWP_NOACTIVATE |
                        SWP_FRAMECHANGED
                    )) {
                    Log::ErrorFmt(
                        "DMM unlock size failed: "
                        "SetWindowPos error=%lu",
                        GetLastError()
                    );
                    return;
                }

                Log::Info(
                    "DMM window size unlocked."
                );
            }).detach();
        }

        // Bundle paths are resolved from the selected resource view at load time.
#endif // GKMS_WINDOWS
#ifdef GKMS_HOSTED
        logStartupStage("remaining hooks attempted");
#endif
    }

    // Unity objects and asset bundles are main-thread work. They are split out
    // of StartInjectFunctions because the hosted build calls that from a loader
    // worker during onRuntimeReady; creating an Il2CppString or starting an
    // AssetBundle request there kills the process.
    void ReloadResourceAssets() {
        LocalifyData::ReadOrFallback<bool>(false, [] {
            LoadExtraAssetBundle();
            HomeVoiceSubtitle::ReloadSource();
            return true;
        }, [](const char* error) {
            static std::atomic<unsigned> reports{};
            if (reports.fetch_add(1) < 8) Log::ErrorFmt("Resource asset refresh refused; existing native assets retained: %s", error);
        });
    }

    void StartManagedBootstrap() {
#ifdef GKMS_WINDOWS
        Log::Info("Loading extra asset bundles on the Unity main thread");
        ReloadResourceAssets();
        GkmsResourceUpdate::CheckUpdateFromAPI(false);
        Log::Info("Extra asset bundle bootstrap finished");
#endif
    }
    // 77 2640 5000

    DEFINE_HOOK(int, il2cpp_init, (const char* domain_name)) {
#ifndef GKMS_WINDOWS
        const auto ret = il2cpp_init_Orig(domain_name);
#else
        const auto ret = 0;
#endif
        // InjectFunctions();

        Log::Info("Waiting for config...");

        while (!Config::isConfigInit) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (!Config::enabled) {
            Log::Info("Plugin not enabled");
            return ret;
        }

        Log::Info("Start init plugin...");

        if (Config::lazyInit) {
            UnityResolveProgress::startInit = true;
            UnityResolveProgress::assembliesProgress.total = 2;
            UnityResolveProgress::assembliesProgress.current = 1;
            UnityResolveProgress::classProgress.total = 43;
            UnityResolveProgress::classProgress.current = 0;
        }

        StartInjectFunctions();
        StartManagedBootstrap();
        GKCamera::initCameraSettings();

        if (Config::lazyInit) {
            UnityResolveProgress::assembliesProgress.current = 2;
            UnityResolveProgress::classProgress.total = 1;
            UnityResolveProgress::classProgress.current = 0;
        }

        try {
            auto local = Local::ParseSnapshot(true); // Empty first installation can still open the updater.
            auto master = MasterLocal::ParseSnapshot();
            Local::PublishSnapshot(std::move(local));
            MasterLocal::PublishSnapshot(std::move(master));
        } catch (const std::exception& error) {
            Log::ErrorFmt("Initial translations failed; updater and panel remain available: %s", error.what());
        }

        UnityResolveProgress::startInit = false;

        Log::Info("Plugin init finished.");
        return ret;
    }

#ifdef GKMS_HOSTED
    bool StartCameraInputHosted() {
        auto il2cpp_module = GetModuleHandle("GameAssembly.dll");
        if (!il2cpp_module) {
            Log::ErrorFmt("GameAssembly.dll not loaded.");
            return false;
        }
        UnityResolve::Init(il2cpp_module, UnityResolve::Mode::Il2Cpp, Config::lazyInit);
        if (!GkmsHosted::RegisterActorEntryBefore("gakuactors.camera-follow", &HookMain::HostedActorEntryBefore)) {
            Log::ErrorFmt("StartCameraInputHosted: actor entry registration failed");
            return false;
        }
        return true;
    }
#endif

    unsigned int SampleFreeCameraState(float outPos[3], float outRot[4], float* outFov, unsigned int* outMode) {
        if (!outPos || !outRot || !outFov || !outMode) return 0u;
        std::lock_guard<std::mutex> lock(GKCamera::baseCameraMutex);
        const auto mode = GKCamera::GetCameraMode();
        *outMode = static_cast<unsigned int>(mode);
        UnityResolve::UnityType::Vector3 pos{};
        UnityResolve::UnityType::Vector3 forward{};
        switch (mode) {
        case GKCamera::CameraMode::FIRST_PERSON: {
            pos = GKCamera::CalcFirstPersonPosition(cachePosition, cacheForward, GKCamera::firstPersonPosOffset);
            forward = cacheForward;
        } break;
        case GKCamera::CameraMode::FOLLOW: {
            const auto lookAt = GKCamera::CalcFollowModeLookAt(cachePosition, GKCamera::followPosOffset, true);
            pos = GKCamera::CalcPositionFromLookAt(lookAt, GKCamera::followPosOffset);
            forward = UnityResolve::UnityType::Vector3(lookAt.x - pos.x, lookAt.y - pos.y, lookAt.z - pos.z);
        } break;
        case GKCamera::CameraMode::FREE:
        default: {
            pos = GKCamera::baseCamera.GetPos();
            const auto lookAt = GKCamera::baseCamera.GetLookAt();
            forward = UnityResolve::UnityType::Vector3(lookAt.x - pos.x, lookAt.y - pos.y, lookAt.z - pos.z);
        } break;
        }
        UnityResolve::UnityType::Quaternion q{};
        const UnityResolve::UnityType::Vector3 worldUp{0, 1, 0};
        const auto& up = mode == GKCamera::CameraMode::FREE ? g_freeCameraUp : worldUp;
        if (!TryLookRotationQuat(forward, up, &q) && !TryLookRotationQuat(forward, worldUp, &q))
            return 0u;
        outPos[0] = pos.x;
        outPos[1] = pos.y;
        outPos[2] = pos.z;
        outRot[0] = q.x;
        outRot[1] = q.y;
        outRot[2] = q.z;
        outRot[3] = q.w;
        *outFov = GKCamera::baseCamera.fov;
        return 1u;
    }

    void SeedFreeCameraFromState(const float pos[3], const float rot[4], float fov) {
        if (!pos || !rot) return;
        const float x = rot[0], y = rot[1], z = rot[2], w = rot[3];
        const float fx = 2.0f * (x * z + w * y);
        const float fy = 2.0f * (y * z - w * x);
        const float fz = 1.0f - 2.0f * (x * x + y * y);
        const float lenSq = fx * fx + fy * fy + fz * fz;
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]) ||
            !std::isfinite(lenSq) || lenSq < 1e-8f) {
            return;
        }
        const float invLen = 1.0f / std::sqrt(lenSq);
        const float ux = fx * invLen;
        const float uy = std::clamp(fy * invLen, -1.0f, 1.0f);
        const float uz = fz * invLen;

        std::lock_guard<std::mutex> lock(GKCamera::baseCameraMutex);
        GKCamera::baseCamera.setPos(pos[0], pos[1], pos[2]);
        const float r = BaseCamera::look_radius > 0.1f ? BaseCamera::look_radius : 5.0f;
        GKCamera::baseCamera.setLookAt(pos[0] + ux * r, pos[1] + uy * r, pos[2] + uz * r);
        constexpr float kRadToDeg = 57.2957795f;
        GKCamera::baseCamera.horizontalAngle = std::asin(uy) * kRadToDeg;
        GKCamera::baseCamera.verticalAngle = std::atan2(ux, -uz) * kRadToDeg;
        g_freeCameraUp = {2.0f * (x * y - w * z), 1.0f - 2.0f * (x * x + z * z),
                          2.0f * (y * z + w * x)};
        GKCamera::SetCameraMode(GKCamera::CameraMode::FREE);
        if (std::isfinite(fov) && fov >= 1.0f && fov <= 179.0f) {
            GKCamera::baseCamera.fov = fov;
        }
    }
}


namespace GakumasLocal::Hook {
    void Install() {
        const auto hookInstaller = Plugin::GetInstance().GetHookInstaller();

        Log::Info("Installing hook");

#ifndef GKMS_WINDOWS
        ADD_HOOK(HookMain::il2cpp_init,
            Plugin::GetInstance().GetHookInstaller()->LookupSymbol("il2cpp_init"));
#else
        HookMain::il2cpp_init_Hook(nullptr);
#endif


        Log::Info("Hook installed");
    }
}
