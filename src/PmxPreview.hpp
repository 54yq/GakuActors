#pragma once

#include "PmxPreviewStream.hpp"
#include "PmxSosPlayback.hpp"
#include "PmxMaterialStyle.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GakuActors::pmx_preview {

inline std::filesystem::path Utf8ToPath(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int wideLen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (wideLen <= 0) return {};
    std::wstring wide(wideLen, L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), wide.data(), wideLen) != wideLen)
        return {};
    return std::filesystem::path(std::move(wide));
}

inline std::string PathToUtf8(const std::filesystem::path& path) {
    const auto& wide = path.native();
    if (wide.empty()) return {};
    const int utf8Len = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) return {};
    std::string utf8(utf8Len, '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), utf8.data(), utf8Len, nullptr, nullptr) != utf8Len)
        return {};
    return utf8;
}

struct AttachmentStatus {
    int instance{}, scene{};
    std::string path, format, state, error;
    uint32_t vertexCount{}, frameCount{}, currentFrame{};
    double elapsed{};
    bool paused{};
};

namespace detail {

using Method = const void*;
using Clock = std::chrono::steady_clock;
using LogFn = std::function<void(const std::string&, bool warning)>;
using MainThreadFn = std::function<bool()>;
using FindActorFn = std::function<void*(int instance, int scene)>;

struct Bounds {
    Position center;
    Position extents;
};
static_assert(sizeof(Bounds) == 6 * sizeof(float));

struct Il2Cpp {
    HMODULE module{};
    void* (*domainGet)(){};
    const void** (*assemblies)(void*, size_t*){};
    void* (*image)(const void*){};
    void* (*classFind)(void*, const char*, const char*){};
    void* (*objectClass)(void*){};
    void* (*parent)(void*){};
    bool (*assignable)(void*, void*){};
    const char* (*className)(void*){};
    const char* (*classNamespace)(void*){};
    const void* (*methods)(void*, void**){};
    const char* (*methodName)(const void*){};
    uint32_t (*methodCount)(const void*){};
    uint32_t (*methodFlags)(const void*, uint32_t*){};
    void* (*param)(const void*, uint32_t){};
    void* (*result)(const void*){};
    int (*typeCode)(void*){};
    bool (*byRef)(void*){};
    void* (*fromType)(void*){};
    void* (*invoke)(const void*, void*, void**, void**){};
    void* (*unbox)(void*){};
    int (*stringLength)(void*){};
    const wchar_t* (*stringChars)(void*){};
    void* (*stringNew)(const char*){};
    const void* (*classType)(void*){};
    void* (*typeObject)(const void*){};
    uintptr_t (*arrayLength)(void*){};
    void* (*arrayNew)(void*, uintptr_t){};
    void* (*arrayClass)(void*, uint32_t){};
    uint32_t (*arrayHeaderSize)(){};
    void* (*objectNew)(void*){};
    void* (*newHandle)(void*, bool){};
    void* (*handleTarget)(void*){};
    void (*freeHandle)(void*){};
    int (*valueSize)(void*, uint32_t*){};
    bool ready{};

    template<class T>
    bool Export(T& fn, const char* name) {
        fn = reinterpret_cast<T>(GetProcAddress(module, name));
        return fn != nullptr;
    }

    bool Resolve(HMODULE mod) {
        if (ready && module == mod) return true;
        if (!mod) return false;
        module = mod;
        const bool ok =
            Export(domainGet, "il2cpp_domain_get") &&
            Export(assemblies, "il2cpp_domain_get_assemblies") &&
            Export(image, "il2cpp_assembly_get_image") &&
            Export(classFind, "il2cpp_class_from_name") &&
            Export(objectClass, "il2cpp_object_get_class") &&
            Export(parent, "il2cpp_class_get_parent") &&
            Export(assignable, "il2cpp_class_is_assignable_from") &&
            Export(className, "il2cpp_class_get_name") &&
            Export(classNamespace, "il2cpp_class_get_namespace") &&
            Export(methods, "il2cpp_class_get_methods") &&
            Export(methodName, "il2cpp_method_get_name") &&
            Export(methodCount, "il2cpp_method_get_param_count") &&
            Export(methodFlags, "il2cpp_method_get_flags") &&
            Export(param, "il2cpp_method_get_param") &&
            Export(result, "il2cpp_method_get_return_type") &&
            Export(typeCode, "il2cpp_type_get_type") &&
            Export(byRef, "il2cpp_type_is_byref") &&
            Export(fromType, "il2cpp_class_from_type") &&
            Export(invoke, "il2cpp_runtime_invoke") &&
            Export(unbox, "il2cpp_object_unbox") &&
            Export(stringLength, "il2cpp_string_length") &&
            Export(stringChars, "il2cpp_string_chars") &&
            Export(stringNew, "il2cpp_string_new") &&
            Export(classType, "il2cpp_class_get_type") &&
            Export(typeObject, "il2cpp_type_get_object") &&
            Export(arrayLength, "il2cpp_array_length") &&
            Export(arrayNew, "il2cpp_array_new") &&
            Export(arrayClass, "il2cpp_array_class_get") &&
            Export(arrayHeaderSize, "il2cpp_array_object_header_size") &&
            Export(objectNew, "il2cpp_object_new") &&
            Export(newHandle, "il2cpp_gchandle_new") &&
            Export(handleTarget, "il2cpp_gchandle_get_target") &&
            Export(freeHandle, "il2cpp_gchandle_free") &&
            Export(valueSize, "il2cpp_class_value_size");
        ready = ok;
        return ok;
    }

    void* FindClass(const char* assemblyName, const char* ns, const char* name) const {
        if (!ready) return nullptr;
        void* domain = domainGet();
        if (!domain) return nullptr;
        size_t count = 0;
        const void** list = assemblies(domain, &count);
        if (!list || count > 8192) return nullptr;
        for (size_t i = 0; i < count; ++i) {
            void* img = image(list[i]);
            if (!img) continue;
            if (assemblyName) {
                if (void* klass = classFind(img, ns, name)) {
                    (void)assemblyName;
                    return klass;
                }
            } else if (void* klass = classFind(img, ns, name)) {
                return klass;
            }
        }
        return nullptr;
    }

    struct ParamSpec {
        int code{};
        void* klass{};
        bool isByRef{};
    };

    Method FindMethod(void* klass, const char* name, bool isStatic, ParamSpec ret,
        std::initializer_list<ParamSpec> params) const {
        if (!ready || !klass) return nullptr;
        for (void* c = klass; c; c = parent(c)) {
            Method found = nullptr;
            void* it = nullptr;
            while (Method m = methods(c, &it)) {
                if (std::strcmp(methodName(m), name) != 0) continue;
                if (methodCount(m) != params.size()) continue;
                uint32_t impl = 0;
                if (((methodFlags(m, &impl) & 0x10) != 0) != isStatic) continue;
                void* rt = result(m);
                if (!rt || byRef(rt) != ret.isByRef) continue;
                if (ret.code && typeCode(rt) != ret.code) continue;
                if (ret.klass && fromType(rt) != ret.klass) continue;
                bool match = true;
                uint32_t idx = 0;
                for (const auto& p : params) {
                    void* pt = param(m, idx++);
                    if (!pt || byRef(pt) != p.isByRef) { match = false; break; }
                    if (p.code && typeCode(pt) != p.code) { match = false; break; }
                    if (p.klass && fromType(pt) != p.klass) { match = false; break; }
                }
                if (!match) continue;
                if (found) return nullptr;
                found = m;
            }
            if (found) return found;
        }
        return nullptr;
    }

    void* Invoke(Method method, void* self = nullptr, void** args = nullptr) const {
        if (!method || !invoke) return nullptr;
        void* exception = nullptr;
        void* res = invoke(method, self, args, &exception);
        return exception ? nullptr : res;
    }

    bool Call(Method method, void* self = nullptr, void** args = nullptr) const {
        if (!method || !invoke) return false;
        void* exception = nullptr;
        invoke(method, self, args, &exception);
        return !exception;
    }

    bool ReadText(void* str, std::string& out) const {
        out.clear();
        if (!str || !objectClass || !className || !classNamespace) return false;
        void* klass = objectClass(str);
        if (!klass || std::strcmp(classNamespace(klass), "System") != 0 ||
            std::strcmp(className(klass), "String") != 0) return false;
        const int len = stringLength(str);
        if (len < 0 || len > 4096) return false;
        if (!len) return true;
        const wchar_t* chars = stringChars(str);
        if (!chars) return false;
        const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, chars, len, nullptr, 0, nullptr, nullptr);
        if (bytes <= 0) return false;
        out.resize(bytes);
        return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, chars, len, out.data(), bytes, nullptr, nullptr) == bytes;
    }
};

struct HandleDeleter {
    const Il2Cpp* il2cpp{};
    void operator()(void* handle) const noexcept {
        if (handle && il2cpp && il2cpp->freeHandle) il2cpp->freeHandle(handle);
    }
};
using Handle = std::unique_ptr<void, HandleDeleter>;

inline Handle Keep(const Il2Cpp& api, void* object) {
    return Handle(object && api.newHandle ? api.newHandle(object, false) : nullptr, HandleDeleter{&api});
}

inline void* Target(const Handle& handle) noexcept {
    return handle && handle.get_deleter().il2cpp && handle.get_deleter().il2cpp->handleTarget
        ? handle.get_deleter().il2cpp->handleTarget(handle.get())
        : nullptr;
}

struct Unity {
    void *go{}, *transform{}, *mesh{}, *material{}, *meshFilter{}, *meshRenderer{}, *skinnedType{};
    void *vector{}, *integer{}, *color32{}, *vector2{}, *boundsType{}, *rendererType{};
    void *componentType{}, *componentArray{}, *propertyBlockType{}, *byteType{}, *texture2D{}, *sceneClass{};
    Method goCtor{}, meshCtor{}, materialCtor{}, materialCloneCtor{}, addComponent{}, getTransform{}, setParent{};
    Method getLayer{}, setLayer{}, setActive{}, setVertices{}, getVertices{}, setTriangles{};
    Method setSubmeshTriangles{}, recalcBounds{}, recalcBoundsWithFlags{}, setIndexFormat{}, recalcNormals{};
    Method markDynamic{}, setMesh{}, setMaterial{}, shaderFind{}, shaderSupported{}, setColor{}, defaultMaterial{};
    Method setColors32{}, setUv{}, getUv{}, getMaterialShader{}, setNamedColor{}, getActive{}, getEnabled{}, setEnabled{};
    Method getVisible{}, getBounds{}, getName{}, getWhiteTexture{}, materialHasProperty{}, setNamedTexture{};
    Method getRenderingLayerMask{}, setRenderingLayerMask{};
    Method blockCtor{}, blockDispose{}, blockEmpty{}, getBlock{}, setBlock{}, getIndexedBlock{}, setIndexedBlock{};
    Method setSubmeshCount{}, setTriangleRange{}, getMaterialArray{}, setMaterialArray{}, arraySet{};
    Method textureCtor{}, imageLoad{}, materialHasTexture{}, materialHasFloat{}, materialHasColor{}, setNamedFloat{};
    Method getNamedFloat{}, alive{}, destroy{}, getInstanceId{}, componentGo{}, goScene{};
    Method getRenderers{}, getSharedMaterial{};
    uint32_t arrayHeader{};
    bool ready{};

    bool Resolve(const Il2Cpp& api, const LogFn& log) {
        if (ready) return true;
        if (!api.ready) return false;
        const auto core = [&](const char* name) { return api.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", name); };
        const auto object = core("Object"), component = core("Component"), renderer = core("Renderer");
        const auto shader = core("Shader"), color = core("Color"), texture = core("Texture"), texture2d = core("Texture2D");
        const auto meshFlags = api.FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "MeshUpdateFlags");
        const auto indexFormat = api.FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "IndexFormat");
        const auto systemType = api.FindClass("mscorlib.dll", "System", "Type");
        const auto systemArray = api.FindClass("mscorlib.dll", "System", "Array");
        sceneClass = api.FindClass("UnityEngine.CoreModule.dll", "UnityEngine.SceneManagement", "Scene");
        integer = api.FindClass("mscorlib.dll", "System", "Int32");
        byteType = api.FindClass("mscorlib.dll", "System", "Byte");
        go = core("GameObject");
        transform = core("Transform");
        mesh = core("Mesh");
        material = core("Material");
        meshFilter = core("MeshFilter");
        meshRenderer = core("MeshRenderer");
        skinnedType = core("SkinnedMeshRenderer");
        vector = core("Vector3");
        color32 = core("Color32");
        vector2 = core("Vector2");
        boundsType = core("Bounds");
        rendererType = renderer;
        componentType = component;
        propertyBlockType = core("MaterialPropertyBlock");
        texture2D = texture2d;

        if (!object || !component || !renderer || !shader || !color || !systemType || !integer || !vector ||
            !go || !transform || !mesh || !material || !meshFilter || !meshRenderer || !sceneClass) {
            if (log) log("PMX 预览无法解析 Unity 核心类型", true);
            return false;
        }
        const auto vectorArray = api.arrayClass(vector, 1);
        const auto intArray = api.arrayClass(integer, 1);
        componentArray = api.arrayClass(component, 1);
        uint32_t alignment = 0;
        arrayHeader = api.arrayHeaderSize();
        if (!vectorArray || !intArray || arrayHeader < 24 || arrayHeader > 64 ||
            arrayHeader % alignof(Position) != 0 || api.valueSize(vector, &alignment) != sizeof(Position) ||
            api.valueSize(integer, &alignment) != sizeof(int32_t) || api.valueSize(sceneClass, &alignment) != sizeof(int32_t)) {
            if (log) log("PMX 预览数组或 Vector3/Scene 布局校验失败", true);
            return false;
        }

        goCtor = api.FindMethod(go, ".ctor", false, {0x01}, {{0x0e}});
        meshCtor = api.FindMethod(mesh, ".ctor", false, {0x01}, {});
        materialCtor = api.FindMethod(material, ".ctor", false, {0x01}, {{0x12, shader}});
        materialCloneCtor = api.FindMethod(material, ".ctor", false, {0x01}, {{0x12, material}});
        addComponent = api.FindMethod(go, "AddComponent", false, {0x12, component}, {{0x12, systemType}});
        getTransform = api.FindMethod(go, "get_transform", false, {0x12, transform}, {});
        setParent = api.FindMethod(transform, "SetParent", false, {0x01}, {{0x12, transform}, {0x02}});
        getLayer = api.FindMethod(go, "get_layer", false, {0x08}, {});
        setLayer = api.FindMethod(go, "set_layer", false, {0x01}, {{0x08}});
        setActive = api.FindMethod(go, "SetActive", false, {0x01}, {{0x02}});
        getActive = api.FindMethod(go, "get_activeInHierarchy", false, {0x02}, {});
        componentGo = api.FindMethod(component, "get_gameObject", false, {0x12, go}, {});
        goScene = api.FindMethod(go, "get_scene", false, {0x11, sceneClass}, {});
        getRenderers = api.FindMethod(go, "GetComponentsInChildren", false, {0x1d, componentArray}, {{0x12, systemType}, {0x02}});
        setVertices = api.FindMethod(mesh, "set_vertices", false, {0x01}, {{0x1d, vectorArray}});
        getVertices = api.FindMethod(mesh, "get_vertices", false, {0x1d, vectorArray}, {});
        setTriangles = api.FindMethod(mesh, "set_triangles", false, {0x01}, {{0x1d, intArray}});
        setSubmeshTriangles = api.FindMethod(mesh, "SetTriangles", false, {0x01}, {{0x1d, intArray}, {0x08}});
        setSubmeshCount = api.FindMethod(mesh, "set_subMeshCount", false, {0x01}, {{0x08}});
        setTriangleRange = api.FindMethod(mesh, "SetTriangles", false, {0x01},
            {{0x1d, intArray}, {0x08}, {0x08}, {0x08}, {0x02}, {0x08}});
        if (indexFormat && api.valueSize(indexFormat, &alignment) == sizeof(int32_t))
            setIndexFormat = api.FindMethod(mesh, "set_indexFormat", false, {0x01}, {{0x11, indexFormat}});
        recalcBounds = api.FindMethod(mesh, "RecalculateBounds", false, {0x01}, {});
        if (meshFlags && api.valueSize(meshFlags, &alignment) == sizeof(int32_t))
            recalcBoundsWithFlags = api.FindMethod(mesh, "RecalculateBounds", false, {0x01}, {{0x11, meshFlags}});
        recalcNormals = api.FindMethod(mesh, "RecalculateNormals", false, {0x01}, {});
        markDynamic = api.FindMethod(mesh, "MarkDynamic", false, {0x01}, {});
        setMesh = api.FindMethod(meshFilter, "set_sharedMesh", false, {0x01}, {{0x12, mesh}});
        getInstanceId = api.FindMethod(object, "GetInstanceID", false, {0x08}, {});
        setMaterial = api.FindMethod(renderer, "set_sharedMaterial", false, {0x01}, {{0x12, material}});
        getSharedMaterial = api.FindMethod(renderer, "get_sharedMaterial", false, {0x12, material}, {});
        if (const auto materialArray = api.arrayClass(material, 1)) {
            setMaterialArray = api.FindMethod(renderer, "set_sharedMaterials", false, {0x01}, {{0x1d, materialArray}});
            getMaterialArray = api.FindMethod(renderer, "get_sharedMaterials", false, {0x1d, materialArray}, {});
        }
        if (systemArray) arraySet = api.FindMethod(systemArray, "SetValue", false, {0x01}, {{0x1c}, {0x08}});
        getEnabled = api.FindMethod(renderer, "get_enabled", false, {0x02}, {});
        setEnabled = api.FindMethod(renderer, "set_enabled", false, {0x01}, {{0x02}});
        getVisible = api.FindMethod(renderer, "get_isVisible", false, {0x02}, {});
        getRenderingLayerMask = api.FindMethod(renderer, "get_renderingLayerMask", false, {0x09}, {});
        setRenderingLayerMask = api.FindMethod(renderer, "set_renderingLayerMask", false, {0x01}, {{0x09}});
        if (propertyBlockType) {
            blockCtor = api.FindMethod(propertyBlockType, ".ctor", false, {0x01}, {});
            blockDispose = api.FindMethod(propertyBlockType, "Dispose", false, {0x01}, {});
            blockEmpty = api.FindMethod(propertyBlockType, "get_isEmpty", false, {0x02}, {});
            getBlock = api.FindMethod(renderer, "GetPropertyBlock", false, {0x01}, {{0x12, propertyBlockType}});
            setBlock = api.FindMethod(renderer, "SetPropertyBlock", false, {0x01}, {{0x12, propertyBlockType}});
            getIndexedBlock = api.FindMethod(renderer, "GetPropertyBlock", false, {0x01}, {{0x12, propertyBlockType}, {0x08}});
            setIndexedBlock = api.FindMethod(renderer, "SetPropertyBlock", false, {0x01}, {{0x12, propertyBlockType}, {0x08}});
            if (!getBlock) getBlock = api.FindMethod(renderer, "Internal_GetPropertyBlock", false, {0x01}, {{0x12, propertyBlockType}});
            if (!setBlock) setBlock = api.FindMethod(renderer, "Internal_SetPropertyBlock", false, {0x01}, {{0x12, propertyBlockType}});
            if (!getIndexedBlock) getIndexedBlock = api.FindMethod(renderer, "Internal_GetPropertyBlockMaterialIndex", false,
                {0x01}, {{0x12, propertyBlockType}, {0x08}});
            if (!setIndexedBlock) setIndexedBlock = api.FindMethod(renderer, "Internal_SetPropertyBlockMaterialIndex", false,
                {0x01}, {{0x12, propertyBlockType}, {0x08}});
        }
        if (boundsType && api.valueSize(boundsType, &alignment) == sizeof(Bounds))
            getBounds = api.FindMethod(renderer, "get_bounds", false, {0x11, boundsType}, {});
        shaderFind = api.FindMethod(shader, "Find", true, {0x12, shader}, {{0x0e}});
        shaderSupported = api.FindMethod(shader, "get_isSupported", false, {0x02}, {});
        if (api.valueSize(color, &alignment) == 4 * sizeof(float)) {
            setColor = api.FindMethod(material, "set_color", false, {0x01}, {{0x11, color}});
            setNamedColor = api.FindMethod(material, "SetColor", false, {0x01}, {{0x0e}, {0x11, color}});
        }
        defaultMaterial = api.FindMethod(material, "GetDefaultMaterial", true, {0x12, material}, {});
        getMaterialShader = api.FindMethod(material, "get_shader", false, {0x12, shader}, {});
        getName = api.FindMethod(object, "get_name", false, {0x0e}, {});
        if (texture2d) getWhiteTexture = api.FindMethod(texture2d, "get_whiteTexture", true, {0x12, texture2d}, {});
        materialHasProperty = api.FindMethod(material, "HasProperty", false, {0x02}, {{0x0e}});
        materialHasTexture = api.FindMethod(material, "HasTexture", false, {0x02}, {{0x0e}});
        materialHasFloat = api.FindMethod(material, "HasFloat", false, {0x02}, {{0x0e}});
        materialHasColor = api.FindMethod(material, "HasColor", false, {0x02}, {{0x0e}});
        setNamedFloat = api.FindMethod(material, "SetFloat", false, {0x01}, {{0x0e}, {0x0c}});
        getNamedFloat = api.FindMethod(material, "GetFloat", false, {0x0c}, {{0x0e}});
        if (texture) setNamedTexture = api.FindMethod(material, "SetTexture", false, {0x01}, {{0x0e}, {0x12, texture}});
        if (texture2d && byteType) {
            const auto bytes = api.arrayClass(byteType, 1);
            const auto conversion = api.FindClass("UnityEngine.ImageConversionModule.dll", "UnityEngine", "ImageConversion");
            textureCtor = api.FindMethod(texture2d, ".ctor", false, {0x01}, {{0x08}, {0x08}});
            if (bytes && conversion)
                imageLoad = api.FindMethod(conversion, "LoadImage", true, {0x02}, {{0x12, texture2d}, {0x1d, bytes}, {0x02}});
        }
        if (const auto array = color32 && api.valueSize(color32, &alignment) == 4 ? api.arrayClass(color32, 1) : nullptr)
            setColors32 = api.FindMethod(mesh, "set_colors32", false, {0x01}, {{0x1d, array}});
        if (const auto array = vector2 && api.valueSize(vector2, &alignment) == 2 * sizeof(float) ? api.arrayClass(vector2, 1) : nullptr) {
            setUv = api.FindMethod(mesh, "set_uv", false, {0x01}, {{0x1d, array}});
            getUv = api.FindMethod(mesh, "get_uv", false, {0x1d, array}, {});
        }
        alive = api.FindMethod(object, "op_Implicit", true, {0x02}, {{0x12, object}});
        destroy = api.FindMethod(object, "Destroy", true, {0x01}, {{0x12, object}});

        bool ok = true;
        const std::pair<Method, const char*> required[]{
            {goCtor, "GameObject.ctor"}, {meshCtor, "Mesh.ctor"}, {addComponent, "GameObject.AddComponent"},
            {getTransform, "GameObject.transform"}, {setParent, "Transform.SetParent"},
            {setActive, "GameObject.SetActive"}, {componentGo, "Component.gameObject"},
            {goScene, "GameObject.scene"}, {getRenderers, "GameObject.GetComponentsInChildren"},
            {getEnabled, "Renderer.enabled"}, {setEnabled, "Renderer.set_enabled"},
            {setVertices, "Mesh.vertices"}, {setTriangles ? setTriangles : setSubmeshTriangles, "Mesh.triangles"},
            {recalcBounds ? recalcBounds : recalcBoundsWithFlags, "Mesh.RecalculateBounds"},
            {setMesh, "MeshFilter.sharedMesh"}, {setMaterial, "Renderer.sharedMaterial"},
            {alive, "Object.op_Implicit"}, {destroy, "Object.Destroy"}, {getInstanceId, "Object.GetInstanceID"},
        };
        for (const auto& [method, name] : required) {
            if (method) continue;
            if (log) log(std::string("PMX 预览缺少托管方法：") + name, true);
            ok = false;
        }
        if (!(shaderFind && materialCtor) && !defaultMaterial && !materialCloneCtor && !getMaterialShader) {
            if (log) log("PMX 预览无法创建可用材质", true);
            ok = false;
        }
        ready = ok;
        return ok;
    }

    bool IsAlive(const Il2Cpp& api, void* object) const {
        if (!object || !alive) return false;
        void* args[]{object};
        const auto value = api.Invoke(alive, nullptr, args);
        const auto* result = value ? static_cast<const bool*>(api.unbox(value)) : nullptr;
        return result && *result;
    }

    int Flag(const Il2Cpp& api, Method getter, void* object) const {
        if (!getter || !object) return -1;
        const auto value = api.Invoke(getter, object);
        const auto* flag = value ? static_cast<const bool*>(api.unbox(value)) : nullptr;
        return flag ? static_cast<int>(*flag) : -1;
    }

    int Instance(const Il2Cpp& api, void* object) const {
        if (!IsAlive(api, object) || !getInstanceId) return 0;
        void* boxed = api.Invoke(getInstanceId, object);
        const auto* id = boxed ? static_cast<const int*>(api.unbox(boxed)) : nullptr;
        return id ? *id : 0;
    }

    int Layer(const Il2Cpp& api, void* gameObject) const {
        if (!getLayer || !gameObject) return -1;
        const auto value = api.Invoke(getLayer, gameObject);
        const auto* layer = value ? static_cast<const int32_t*>(api.unbox(value)) : nullptr;
        return layer && *layer >= 0 && *layer <= 31 ? *layer : -1;
    }

    int SceneOf(const Il2Cpp& api, void* gameObject) const {
        if (!IsAlive(api, gameObject) || !goScene) return 0;
        void* boxed = api.Invoke(goScene, gameObject);
        const auto* handle = boxed && api.objectClass(boxed) == sceneClass
            ? static_cast<const int32_t*>(api.unbox(boxed)) : nullptr;
        return handle ? *handle : 0;
    }

    bool ShaderUsable(const Il2Cpp& api, void* shader) const {
        return IsAlive(api, shader) && (!shaderSupported || Flag(api, shaderSupported, shader) == 1);
    }

    bool RenderingLayerMask(const Il2Cpp& api, void* renderer, uint32_t& mask) const {
        if (!getRenderingLayerMask) return false;
        const auto value = api.Invoke(getRenderingLayerMask, renderer);
        const auto* result = value ? static_cast<const uint32_t*>(api.unbox(value)) : nullptr;
        if (!result) return false;
        mask = *result;
        return true;
    }

    void CopyRendererState(const Il2Cpp& api, void* source, void* preview, bool copyPropertyBlocks) const {
        if (!source || !api.assignable(rendererType, api.objectClass(source)) || !IsAlive(api, source)) return;
        uint32_t nativeMask = 0;
        if (RenderingLayerMask(api, source, nativeMask) && setRenderingLayerMask) {
            void* maskArgs[]{&nativeMask};
            api.Call(setRenderingLayerMask, preview, maskArgs);
        }
        if (copyPropertyBlocks && blockCtor && ((getBlock && setBlock) || (getIndexedBlock && setIndexedBlock))) {
            const auto block = Keep(api, api.objectNew(propertyBlockType));
            if (block && api.Call(blockCtor, Target(block))) {
                int32_t slot = 0;
                void* args[]{Target(block), &slot};
                if (getBlock && setBlock && api.Call(getBlock, source, args) && Flag(api, blockEmpty, args[0]) != 1)
                    api.Call(setBlock, preview, args);
                if (getIndexedBlock && setIndexedBlock && api.Call(getIndexedBlock, source, args) && Flag(api, blockEmpty, args[0]) != 1)
                    api.Call(setIndexedBlock, preview, args);
                if (blockDispose) api.Call(blockDispose, Target(block));
            }
        }
    }

    void Destroy(const Il2Cpp& api, void* object) const {
        if (!IsAlive(api, object) || !destroy) return;
        void* args[]{object};
        api.Call(destroy, nullptr, args);
    }

    bool SetTriangles(const Il2Cpp& api, void* targetMesh, void* triangles) const {
        int32_t submesh = 0;
        void* args[]{triangles, &submesh};
        return api.Call(setTriangles ? setTriangles : setSubmeshTriangles, targetMesh, args);
    }

    bool SetMaterialTriangles(const Il2Cpp& api, void* targetMesh, void* triangles, const PreviewStream& stream) const {
        if (!stream.HasMaterials()) return SetTriangles(api, targetMesh, triangles);
        if (!setSubmeshCount) return false;
        int32_t count = static_cast<int32_t>(stream.materials.size());
        void* countArgs[]{&count};
        if (!api.Call(setSubmeshCount, targetMesh, countArgs)) return false;
        int32_t start = 0, base = 0;
        bool recalculate = false;
        for (int32_t slot = 0; slot < count; ++slot) {
            const auto& surface = stream.materials[slot];
            int32_t length = static_cast<int32_t>(surface.indexCount);
            if (surface.diffuse[3] == 0.0f) {
                start += length;
                continue;
            }
            if (setTriangleRange) {
                void* args[]{triangles, &start, &length, &slot, &recalculate, &base};
                if (!api.Call(setTriangleRange, targetMesh, args)) return false;
            } else {
                const auto indices = Keep(api, api.arrayNew(integer, length));
                if (!indices || api.arrayLength(Target(indices)) != static_cast<uintptr_t>(length)) return false;
                std::memcpy(static_cast<unsigned char*>(Target(indices)) + arrayHeader,
                    stream.triangles.data() + start, static_cast<size_t>(length) * sizeof(int32_t));
                void* args[]{Target(indices), &slot};
                if (!api.Call(setSubmeshTriangles, targetMesh, args)) return false;
            }
            start += length;
        }
        return true;
    }

    Handle DecodeTexture(const Il2Cpp& api, const PreviewTexture& encoded) const {
        if (!textureCtor || !imageLoad) return Keep(api, nullptr);
        const auto bytes = Keep(api, api.arrayNew(byteType, encoded.encoded.size()));
        if (!bytes || api.arrayLength(Target(bytes)) != encoded.encoded.size()) return Keep(api, nullptr);
        std::memcpy(static_cast<uint8_t*>(Target(bytes)) + arrayHeader, encoded.encoded.data(), encoded.encoded.size());
        auto texture = Keep(api, api.objectNew(texture2D));
        if (!texture) return texture;
        int32_t initialSize = 2;
        void* ctorArgs[]{&initialSize, &initialSize};
        if (api.Call(textureCtor, Target(texture), ctorArgs)) {
            bool discardCpuCopy = true;
            void* args[]{Target(texture), Target(bytes), &discardCpuCopy};
            const auto result = api.Invoke(imageLoad, nullptr, args);
            const auto* decoded = result ? static_cast<const bool*>(api.unbox(result)) : nullptr;
            if (decoded && *decoded) return texture;
        }
        Destroy(api, Target(texture));
        return Keep(api, nullptr);
    }

    Handle DeclaredProperty(const Il2Cpp& api, void* materialObject, Method typedCheck, const char* name) const {
        const auto checked = typedCheck ? typedCheck : materialHasProperty;
        if (!checked) return Keep(api, nullptr);
        auto text = Keep(api, api.stringNew(name));
        if (!text) return text;
        void* args[]{Target(text)};
        const auto boxed = api.Invoke(checked, materialObject, args);
        const auto* exists = boxed ? static_cast<const bool*>(api.unbox(boxed)) : nullptr;
        if (!exists || !*exists) text.reset();
        return text;
    }

    bool ApplyTexture(const Il2Cpp& api, void* materialObject, const char* property, void* texture) const {
        if (!texture || !setNamedTexture) return false;
        const auto name = DeclaredProperty(api, materialObject, materialHasTexture, property);
        void* args[]{Target(name), texture};
        return name && api.Call(setNamedTexture, materialObject, args);
    }

    bool ApplyFloat(const Il2Cpp& api, void* materialObject, const char* property, float value) const {
        if (!setNamedFloat) return false;
        const auto name = DeclaredProperty(api, materialObject, materialHasFloat, property);
        void* args[]{Target(name), &value};
        return name && api.Call(setNamedFloat, materialObject, args);
    }

    bool ApplyColor(const Il2Cpp& api, void* materialObject, const char* property, std::array<float, 4> color) const {
        if (!setNamedColor) return false;
        const auto name = DeclaredProperty(api, materialObject, materialHasColor, property);
        void* args[]{Target(name), color.data()};
        return name && api.Call(setNamedColor, materialObject, args);
    }

    bool RecalculateBounds(const Il2Cpp& api, void* targetMesh) const {
        if (recalcBounds) return api.Call(recalcBounds, targetMesh);
        int32_t flags = 0;
        void* args[]{&flags};
        return api.Call(recalcBoundsWithFlags, targetMesh, args);
    }

    bool SupplyPreviewAttributes(const Il2Cpp& api, void* targetMesh, const PreviewStream& stream, Handle* retainedUvs = nullptr) const {
        if (!setColors32 || !setUv) return false;
        const uint32_t count = stream.vertexCount;
        const auto colors = Keep(api, api.arrayNew(color32, count));
        auto uvs = Keep(api, api.arrayNew(vector2, count));
        if (!colors || !uvs || api.arrayLength(Target(colors)) != count || api.arrayLength(Target(uvs)) != count)
            return false;
        std::memset(static_cast<unsigned char*>(Target(colors)) + arrayHeader, 0xff, static_cast<size_t>(count) * 4);
        auto* uvBytes = static_cast<unsigned char*>(Target(uvs)) + arrayHeader;
        void* colorArgs[]{Target(colors)}, *uvArgs[]{Target(uvs)};
        if (stream.HasMaterials()) {
            std::memcpy(uvBytes, stream.uvs.data(), static_cast<size_t>(count) * sizeof(PreviewUv));
            if (!api.Call(setColors32, targetMesh, colorArgs) || !api.Call(setUv, targetMesh, uvArgs)) return false;
            if (retainedUvs) *retainedUvs = std::move(uvs);
            return true;
        }
        Position minimum = stream.At(0, 0), maximum = minimum;
        for (uint32_t i = 1; i < count; ++i) {
            const auto point = stream.At(0, i);
            minimum.x = (std::min)(minimum.x, point.x);
            minimum.y = (std::min)(minimum.y, point.y);
            maximum.x = (std::max)(maximum.x, point.x);
            maximum.y = (std::max)(maximum.y, point.y);
        }
        const float width = maximum.x - minimum.x, height = maximum.y - minimum.y;
        for (uint32_t i = 0; i < count; ++i) {
            const auto point = stream.At(0, i);
            const float uv[]{width > 1e-6f ? (point.x - minimum.x) / width : 0.5f,
                height > 1e-6f ? (point.y - minimum.y) / height : 0.5f};
            std::memcpy(uvBytes + i * sizeof(uv), uv, sizeof(uv));
        }
        return api.Call(setColors32, targetMesh, colorArgs) && api.Call(setUv, targetMesh, uvArgs);
    }

    Handle AddComponent(const Il2Cpp& api, void* root, void* type) const {
        const auto metadata = api.classType(type);
        const auto typeObject = Keep(api, metadata ? api.typeObject(metadata) : nullptr);
        if (!typeObject) return Keep(api, nullptr);
        void* args[]{Target(typeObject)};
        return Keep(api, api.Invoke(addComponent, root, args));
    }

    Handle Anchor(const Il2Cpp& api, void* anchor, int scene, int32_t& layer) const {
        if (!anchor) return Keep(api, nullptr);
        const auto klass = api.objectClass(anchor);
        if (!klass || (!api.assignable(go, klass) && !api.assignable(transform, klass))) return Keep(api, nullptr);
        const bool isGo = api.assignable(go, klass);
        const auto root = Keep(api, isGo ? anchor : api.Invoke(componentGo, anchor));
        if (!root || !IsAlive(api, Target(root))) return Keep(api, nullptr);
        if (SceneOf(api, Target(root)) != scene) return Keep(api, nullptr);
        layer = Layer(api, Target(root));
        return Keep(api, isGo ? api.Invoke(getTransform, Target(root)) : anchor);
    }
};

struct RendererState {
    Handle renderer;
    int instance{};
    bool enabled{};
};

struct Playback {
    const Il2Cpp* il2cpp{};
    const Unity* unity{};
    MainThreadFn onMainThread;
    LogFn log;
    PreviewStream stream;
    std::vector<Position> sampled;
    Handle root, mesh, material, sharedMaterial, vertices, renderer, animatedUvs;
    std::vector<Handle> materialPalette;
    std::vector<Handle> decodedTextures;
    int scene{};
    std::string format;
    Clock::time_point started{};
    std::optional<double> heldElapsed;
    bool paused{};
    uint32_t currentFrame{};

    std::unique_ptr<sos_stream::Source> sosSource;
    std::vector<PreviewUv> sosUv;
    sos_stream::Stamp sosDisplayed{};
    bool sosSeekPending{};
    std::vector<std::unique_ptr<sos_stream::Source>>* retiredSink{};

    Playback(const Il2Cpp& api, const Unity& u, MainThreadFn mainThread, LogFn logger,
        std::vector<std::unique_ptr<sos_stream::Source>>* retired)
        : il2cpp(&api), unity(&u), onMainThread(std::move(mainThread)), log(std::move(logger)),
          root(nullptr, HandleDeleter{&api}), mesh(nullptr, HandleDeleter{&api}),
          material(nullptr, HandleDeleter{&api}), sharedMaterial(nullptr, HandleDeleter{&api}),
          vertices(nullptr, HandleDeleter{&api}), renderer(nullptr, HandleDeleter{&api}),
          animatedUvs(nullptr, HandleDeleter{&api}), retiredSink(retired) {}

    void AdoptSos(std::unique_ptr<sos_stream::Source> source) {
        sosSource = std::move(source);
        stream = *sosSource->Appearance();
        sampled = sosSource->positions;
        sosUv = sosSource->uvs;
        stream.positions = sampled;
        sosSource->CancelRequest();
    }

    ~Playback() {
        if (sosSource) {
            sosSource->Stop();
            if (retiredSink) retiredSink->push_back(std::move(sosSource));
            else sosSource->Join();
        }
        if (!onMainThread || !onMainThread()) {
            root.release();
            mesh.release();
            material.release();
            sharedMaterial.release();
            for (auto& entry : materialPalette) entry.release();
            for (auto& entry : decodedTextures) entry.release();
            vertices.release();
            renderer.release();
            animatedUvs.release();
            return;
        }
        if (unity->IsAlive(*il2cpp, Target(root))) {
            bool hidden = false;
            void* args[]{&hidden};
            il2cpp->Call(unity->setActive, Target(root), args);
            unity->Destroy(*il2cpp, Target(root));
        }
        unity->Destroy(*il2cpp, Target(mesh));
        unity->Destroy(*il2cpp, Target(material));
        for (const auto& entry : materialPalette) unity->Destroy(*il2cpp, Target(entry));
        for (const auto& entry : decodedTextures) unity->Destroy(*il2cpp, Target(entry));
    }

    double EffectiveElapsed(Clock::time_point now) const {
        if (heldElapsed) return *heldElapsed;
        return (std::max)(0.0, std::chrono::duration<double>(now - started).count());
    }

    PreviewUv ExpectedUv(PreviewSampleTime time, size_t index) const {
        if (sosSource) return sosUv[index];
        return stream.SampleAnimatedUv(time, index);
    }

    bool UploadAnimatedUvs(PreviewSampleTime time) {
        if (!animatedUvs) return true;
        const auto array = Target(animatedUvs);
        if (!array) return false;
        auto* data = static_cast<unsigned char*>(array) + unity->arrayHeader;
        for (size_t i = 0; i < stream.animatedUvIndices.size(); ++i) {
            const auto uv = ExpectedUv(time, i);
            std::memcpy(data + stream.animatedUvIndices[i] * sizeof(PreviewUv), &uv, sizeof(uv));
        }
        void* args[]{array};
        return il2cpp->Call(unity->setUv, Target(mesh), args);
    }

    bool UploadSample(PreviewSampleTime time, bool updateBounds = true) {
        void* array = Target(vertices);
        if (!array || !mesh) return false;
        std::memcpy(static_cast<unsigned char*>(array) + unity->arrayHeader,
            sampled.data(), sampled.size() * sizeof(Position));
        void* args[]{array};
        const bool ok = il2cpp->Call(unity->setVertices, Target(mesh), args) &&
            UploadAnimatedUvs(time) && (!updateBounds || unity->RecalculateBounds(*il2cpp, Target(mesh)));
        if (ok) currentFrame = time.first;
        return ok;
    }

    bool UploadStatic(double elapsed, bool updateBounds = true) {
        const auto time = stream.TimeAt(elapsed);
        stream.Sample(time, sampled.data());
        return UploadSample(time, updateBounds);
    }

    bool StepSos(Clock::time_point now) {
        const double elapsed = EffectiveElapsed(now);
        const auto desired = stream.TimeAt(elapsed);
        sos_stream::Stamp stamp{};
        const auto state = sosSource->Stage({desired, elapsed}, now, stamp);
        if (state == sos_stream::Status::Pending) return true;
        if (state != sos_stream::Status::Ready) return false;
        sampled.swap(sosSource->positions);
        sosUv.swap(sosSource->uvs);
        bool applied = false;
        try { applied = UploadSample(stamp.time); }
        catch (...) { applied = false; }
        if (applied) {
            sosDisplayed = stamp;
            sosSeekPending = false;
            sosSource->PrefetchAfter(stamp);
            return true;
        }
        sampled.swap(sosSource->positions);
        sosUv.swap(sosSource->uvs);
        return UploadSample(sosDisplayed.time);
    }
};

inline Handle SelectShader(const Il2Cpp& api, const Unity& unity, std::initializer_list<const char*> shaders, const char*& selected) {
    for (const auto* name : shaders) {
        const auto text = Keep(api, api.stringNew(name));
        if (!text) continue;
        void* args[]{Target(text)};
        auto shader = Keep(api, api.Invoke(unity.shaderFind, nullptr, args));
        if (!unity.ShaderUsable(api, Target(shader))) continue;
        selected = name;
        return shader;
    }
    return Keep(api, nullptr);
}

inline Handle CreateMaterial(const Il2Cpp& api, const Unity& unity, Method constructor, void* argument) {
    if (!constructor || !argument) return Keep(api, nullptr);
    auto material = Keep(api, api.objectNew(unity.material));
    void* args[]{argument};
    if (material && api.Call(constructor, Target(material), args) && unity.IsAlive(api, Target(material))) return material;
    unity.Destroy(api, Target(material));
    return Keep(api, nullptr);
}

inline bool CarrierMaterialUsable(const Il2Cpp& api, const Unity& unity, void* reference) {
    return reference && api.assignable(unity.material, api.objectClass(reference)) &&
        unity.IsAlive(api, reference) && (!unity.getMaterialShader ||
            unity.ShaderUsable(api, api.Invoke(unity.getMaterialShader, reference)));
}

inline std::string ShaderName(const Il2Cpp& api, const Unity& unity, void* material, const char* fallback) {
    std::string name;
    const auto shader = Keep(api, api.Invoke(unity.getMaterialShader, material));
    if (!shader || !api.ReadText(api.Invoke(unity.getName, Target(shader)), name)) return fallback;
    return name;
}

inline void ConfigureCarrierClone(const Il2Cpp& api, const Unity& unity, void* material) {
    if (!unity.materialHasProperty) return;
    const auto white = Keep(api, api.Invoke(unity.getWhiteTexture));
    if (white && unity.setNamedTexture) {
        for (const auto* property : {"_MainTex", "_BaseMap", "_BaseColorMap"}) {
            const auto name = Keep(api, api.stringNew(property));
            void* named[]{Target(name)};
            const auto result = name ? api.Invoke(unity.materialHasProperty, material, named) : nullptr;
            const auto* exists = result ? static_cast<const bool*>(api.unbox(result)) : nullptr;
            if (!exists || !*exists) continue;
            void* args[]{Target(name), Target(white)};
            api.Call(unity.setNamedTexture, material, args);
        }
    }
    if (unity.setColor) {
        float color[]{0.98f, 0.47f, 0.15f, 1.0f};
        void* args[]{color};
        api.Call(unity.setColor, material, args);
    }
}

inline bool BuildTexturedPalette(Playback& next, void* reference, std::string& error) {
    const auto& api = *next.il2cpp;
    const auto& unity = *next.unity;
    auto* retainedUvs = next.stream.animatedUvIndices.empty() ? nullptr : &next.animatedUvs;
    if (!unity.arraySet || !unity.setMaterialArray || !unity.setNamedTexture ||
        !unity.SupplyPreviewAttributes(api, Target(next.mesh), next.stream, retainedUvs)) {
        error = "当前 Unity 纹理或 UV 接口不可用";
        return false;
    }

    const char* preferred = "unavailable";
    const bool cloneCarrier = unity.materialCloneCtor && CarrierMaterialUsable(api, unity, reference);
    const auto fallback = cloneCarrier || !unity.materialCtor ? Keep(api, nullptr) : SelectShader(api, unity, {
        "Universal Render Pipeline/Unlit", "Universal Render Pipeline/Lit", "Standard", "Unlit/Texture",
        "Legacy Shaders/Diffuse", "Sprites/Default"}, preferred);
    const auto defaultAsset = !cloneCarrier && !fallback && unity.materialCloneCtor
        ? Keep(api, api.Invoke(unity.defaultMaterial)) : Keep(api, nullptr);
    const Method ctor = cloneCarrier || defaultAsset ? unity.materialCloneCtor : unity.materialCtor;
    void* source = cloneCarrier ? reference : (defaultAsset ? Target(defaultAsset) : Target(fallback));
    if (!source) {
        error = "未找到可用的载体材质或带贴图 Shader";
        return false;
    }

    const size_t inputTextures = next.stream.textures.size(), groups = next.stream.materials.size();
    next.decodedTextures.reserve(inputTextures + 1);
    next.materialPalette.reserve(groups);
    for (const auto& texture : next.stream.textures) {
        auto decoded = unity.DecodeTexture(api, texture);
        if (!decoded) {
            error = "PMX 漫反射贴图解码失败：" + std::to_string(next.decodedTextures.size());
            return false;
        }
        next.decodedTextures.push_back(std::move(decoded));
    }
    const auto array = Keep(api, api.arrayNew(unity.material, groups));
    if (!array || api.arrayLength(Target(array)) != groups) {
        error = "PMX 材质数组分配失败";
        return false;
    }

    const auto white = Keep(api, api.Invoke(unity.getWhiteTexture));
    void* neutralDefinition = nullptr;
    std::string shaderName;
    for (int32_t slot = 0; slot < static_cast<int32_t>(groups); ++slot) {
        auto entry = CreateMaterial(api, unity, ctor, source);
        if (!entry) {
            error = "PMX 材质槽位创建失败：" + std::to_string(slot);
            return false;
        }
        next.materialPalette.push_back(std::move(entry));
        void* instance = Target(next.materialPalette.back());
        if (!slot) {
            shaderName = ShaderName(api, unity, instance, preferred);
            if (shaderName == "Campus/Actor/Default" && inputTextures) {
                PreviewTexture definition;
                const auto& png = pmx_material_style::NeutralDefPng;
                definition.encoded.assign(png.begin(), png.end());
                if (auto decoded = unity.DecodeTexture(api, definition)) {
                    neutralDefinition = Target(decoded);
                    next.decodedTextures.push_back(std::move(decoded));
                }
            }
        }
        const auto& material = next.stream.materials[slot];
        void* authored = material.textureIndex >= 0 ? Target(next.decodedTextures[material.textureIndex]) : nullptr;
        void* diffuse = authored ? authored : Target(white);
        bool diffuseApplied = false;
        for (const auto* property : {"_BaseMap", "_MainTex", "_BaseColorMap", "_BaseTex"})
            diffuseApplied |= unity.ApplyTexture(api, instance, property, diffuse);
        if (authored && !diffuseApplied) {
            error = "PMX 材质 Shader 缺少兼容的漫反射贴图槽位";
            return false;
        }
        bool tinted = false;
        for (const auto* property : {"_BaseColor", "_Color"})
            tinted |= unity.ApplyColor(api, instance, property, material.diffuse);
        if (!tinted && unity.setColor) {
            auto color = material.diffuse;
            void* args[]{color.data()};
            api.Call(unity.setColor, instance, args);
        }
        const bool doubleSided = (material.flags & PreviewMaterial::DoubleSided) != 0;
        const auto styled = pmx_material_style::ApplyCampusBody(shaderName, authored, neutralDefinition,
            doubleSided,
            [&](const char* name, void* texture) { return unity.ApplyTexture(api, instance, name, texture); },
            [&](const char* name, float value) { return unity.ApplyFloat(api, instance, name, value); },
            [&](const char* name, const std::array<float, 4>& color) { return unity.ApplyColor(api, instance, name, color); });
        if (doubleSided && !styled.cullOverride) {
            unity.ApplyFloat(api, instance, "_Cull", 0.0f) || unity.ApplyFloat(api, instance, "_CullMode", 0.0f);
        }
        void* args[]{instance, &slot};
        if (!api.Call(unity.arraySet, Target(array), args)) {
            error = "Unity 拒绝写入 PMX 材质数组槽位：" + std::to_string(slot);
            return false;
        }
    }
    void* args[]{Target(array)};
    if (!api.Call(unity.setMaterialArray, Target(next.renderer), args)) {
        error = "Unity 拒绝绑定 PMX 材质数组";
        return false;
    }
    return true;
}

inline bool BuildBasicMaterial(Playback& next, void* reference, std::string& error) {
    const auto& api = *next.il2cpp;
    const auto& unity = *next.unity;
    const char* selected = "unavailable";
    if (CarrierMaterialUsable(api, unity, reference)) {
        unity.SupplyPreviewAttributes(api, Target(next.mesh), next.stream);
        if (auto clone = CreateMaterial(api, unity, unity.materialCloneCtor, reference)) {
            ConfigureCarrierClone(api, unity, Target(clone));
            next.material = std::move(clone);
        } else {
            next.sharedMaterial = Keep(api, reference);
        }
    }
    if (!next.material && !next.sharedMaterial && unity.materialCtor) {
        if (auto opaque = SelectShader(api, unity, {"Unlit/Color", "Universal Render Pipeline/Unlit",
            "Universal Render Pipeline/Simple Lit", "Universal Render Pipeline/Lit", "Standard", "Legacy Shaders/Diffuse"}, selected)) {
            if (auto mat = CreateMaterial(api, unity, unity.materialCtor, Target(opaque))) {
                if (unity.setColor) {
                    float color[]{0.98f, 0.47f, 0.15f, 1.0f};
                    void* colorArgs[]{color};
                    api.Call(unity.setColor, Target(mat), colorArgs);
                }
                next.material = std::move(mat);
            }
        }
    }
    if (!next.material && !next.sharedMaterial && unity.defaultMaterial) {
        next.sharedMaterial = Keep(api, api.Invoke(unity.defaultMaterial));
        if (next.sharedMaterial && unity.getMaterialShader &&
            !unity.ShaderUsable(api, api.Invoke(unity.getMaterialShader, Target(next.sharedMaterial))))
            next.sharedMaterial.reset();
    }
    if (!next.material && !next.sharedMaterial && unity.materialCtor) {
        if (auto sprite = SelectShader(api, unity, {"Sprites/Default"}, selected)) {
            if (auto mat = CreateMaterial(api, unity, unity.materialCtor, Target(sprite))) {
                if (unity.SupplyPreviewAttributes(api, Target(next.mesh), next.stream)) {
                    if (unity.setNamedColor) {
                        const auto name = Keep(api, api.stringNew("_RendererColor"));
                        float white[]{1.0f, 1.0f, 1.0f, 1.0f};
                        void* args[]{Target(name), white};
                        if (name) api.Call(unity.setNamedColor, Target(mat), args);
                    }
                    next.material = std::move(mat);
                } else {
                    unity.Destroy(api, Target(mat));
                }
            }
        }
    }
    void* mat = Target(next.material ? next.material : next.sharedMaterial);
    void* args[]{mat};
    if (!unity.IsAlive(api, mat) || !api.Call(unity.setMaterial, Target(next.renderer), args)) {
        error = "未能创建可用的纯色预览材质";
        return false;
    }
    return true;
}

inline bool BuildPlayback(Playback& next, void* anchor, int32_t renderLayer, void* reference,
    void* referenceRenderer, std::string& error) {
    const auto& api = *next.il2cpp;
    const auto& unity = *next.unity;
    int32_t layer = -1;
    const auto parent = anchor ? unity.Anchor(api, anchor, next.scene, layer) : Keep(api, nullptr);
    if (anchor && !parent) {
        error = "目标人物锚点不在当前场景中";
        return false;
    }
    const auto name = Keep(api, api.stringNew("GakuActors PMX preview"));
    next.root = Keep(api, api.objectNew(unity.go));
    void* goArgs[]{Target(name)};
    if (!name || !next.root || !api.Call(unity.goCtor, Target(next.root), goArgs)) {
        error = "无法创建 PMX 预览 GameObject";
        return false;
    }
    bool hidden = false;
    void* activeArgs[]{&hidden};
    if (!api.Call(unity.setActive, Target(next.root), activeArgs)) {
        error = "无法初始化 PMX 预览节点状态";
        return false;
    }
    const auto transform = Keep(api, api.Invoke(unity.getTransform, Target(next.root)));
    if (parent) {
        void* parentArgs[]{Target(parent), &hidden};
        if (!transform || !api.Call(unity.setParent, Target(transform), parentArgs)) {
            error = "无法将 PMX 预览挂载到目标人物节点";
            return false;
        }
    }
    if (renderLayer >= 0) layer = renderLayer;
    void* layerArgs[]{&layer};
    if (layer >= 0 && !api.Call(unity.setLayer, Target(next.root), layerArgs)) {
        error = "无法设置 PMX 预览渲染层";
        return false;
    }

    next.mesh = Keep(api, api.objectNew(unity.mesh));
    const auto filter = unity.AddComponent(api, Target(next.root), unity.meshFilter);
    next.renderer = unity.AddComponent(api, Target(next.root), unity.meshRenderer);
    if (!next.mesh || !filter || !next.renderer || !api.Call(unity.meshCtor, Target(next.mesh))) {
        error = "无法创建 PMX Mesh 与 MeshRenderer";
        return false;
    }
    if (unity.markDynamic) api.Call(unity.markDynamic, Target(next.mesh));
    if (next.stream.vertexCount > 65535) {
        int32_t format = 1; // IndexFormat.UInt32
        void* formatArgs[]{&format};
        if (!unity.setIndexFormat || !api.Call(unity.setIndexFormat, Target(next.mesh), formatArgs)) {
            error = "当前环境不支持 UInt32 网格索引";
            return false;
        }
    }
    next.vertices = Keep(api, api.arrayNew(unity.vector, next.stream.vertexCount));
    const auto indices = Keep(api, api.arrayNew(unity.integer, next.stream.triangles.size()));
    if (!next.vertices || !indices || api.arrayLength(Target(next.vertices)) != next.stream.vertexCount ||
        api.arrayLength(Target(indices)) != next.stream.triangles.size()) {
        error = "无法分配 PMX 顶点或索引数组";
        return false;
    }
    std::memcpy(static_cast<unsigned char*>(Target(indices)) + unity.arrayHeader,
        next.stream.triangles.data(), next.stream.triangles.size() * sizeof(int32_t));
    void* meshArgs[]{Target(next.mesh)};
    const double initElapsed = next.heldElapsed.value_or(0.0);
    const bool initialUploaded = next.sosSource
        ? next.UploadSample(next.stream.TimeAt(initElapsed), false)
        : next.UploadStatic(initElapsed, false);
    if (!initialUploaded || !unity.SetMaterialTriangles(api, Target(next.mesh), Target(indices), next.stream) ||
        !unity.RecalculateBounds(api, Target(next.mesh)) || !api.Call(unity.setMesh, Target(filter), meshArgs)) {
        error = "无法上传初始 PMX 网格";
        return false;
    }
    if (unity.recalcNormals) api.Call(unity.recalcNormals, Target(next.mesh));

    const bool textured = next.stream.HasMaterials();
    if (!(textured ? BuildTexturedPalette(next, reference, error) : BuildBasicMaterial(next, reference, error)))
        return false;
    unity.CopyRendererState(api, referenceRenderer, Target(next.renderer), !textured);
    next.stream.textures.clear();
    bool visible = true;
    void* visibleArgs[]{&visible};
    if (!api.Call(unity.setActive, Target(next.root), visibleArgs)) {
        error = "无法激活 PMX 预览节点";
        return false;
    }
    return true;
}

inline bool CaptureCarrierRenderers(const Il2Cpp& api, const Unity& unity, void* go, int scene,
    std::vector<RendererState>& outRenderers, int& renderLayer, Handle& referenceMaterial, Handle& referenceRenderer) {
    auto type = Keep(api, api.typeObject(api.classType(unity.rendererType)));
    bool includeInactive = true;
    void* args[]{Target(type), &includeInactive};
    auto list = Keep(api, type ? api.Invoke(unity.getRenderers, go, args) : nullptr);
    if (!list || api.objectClass(Target(list)) != unity.componentArray) return false;
    const uintptr_t count = api.arrayLength(Target(list));
    if (count == 0 || count > 256) return false;

    std::vector<RendererState> captured;
    captured.reserve(count);
    enum class LayerSource { Anchor, EnabledRenderer, SkinnedMesh, BodyMesh };
    auto source = LayerSource::Anchor;
    auto* elements = reinterpret_cast<void* const*>(static_cast<const unsigned char*>(Target(list)) + unity.arrayHeader);
    for (uintptr_t i = 0; i < count; ++i) {
        auto renderer = Keep(api, elements[i]);
        const int instance = unity.Instance(api, Target(renderer));
        const int enabledFlag = unity.Flag(api, unity.getEnabled, Target(renderer));
        if (!instance || enabledFlag < 0) return false;
        const bool enabled = enabledFlag == 1;
        if (enabled && (source != LayerSource::BodyMesh || !referenceMaterial)) {
            const auto rendererGo = Keep(api, api.Invoke(unity.componentGo, Target(renderer)));
            if (rendererGo && unity.SceneOf(api, Target(rendererGo)) == scene &&
                unity.Flag(api, unity.getActive, Target(rendererGo)) == 1) {
                std::string name;
                if (unity.getName) api.ReadText(api.Invoke(unity.getName, Target(rendererGo)), name);
                auto rendererSource = LayerSource::EnabledRenderer;
                if (unity.skinnedType && api.assignable(unity.skinnedType, api.objectClass(Target(renderer)))) {
                    rendererSource = LayerSource::SkinnedMesh;
                    if (name.find("body") != std::string::npos || name.find("Body") != std::string::npos)
                        rendererSource = LayerSource::BodyMesh;
                }
                const int layer = unity.Layer(api, Target(rendererGo));
                auto material = Keep(api, unity.getSharedMaterial
                    ? api.Invoke(unity.getSharedMaterial, Target(renderer)) : nullptr);
                if (material && (api.objectClass(Target(material)) != unity.material || !unity.IsAlive(api, Target(material))))
                    material.reset();
                const bool betterSource = static_cast<bool>(material) == static_cast<bool>(referenceMaterial)
                    ? rendererSource > source : static_cast<bool>(material);
                if (layer >= 0 && betterSource) {
                    renderLayer = layer;
                    source = rendererSource;
                    referenceMaterial = std::move(material);
                    referenceRenderer = Keep(api, Target(renderer));
                }
            }
        }
        captured.push_back({std::move(renderer), instance, enabled});
    }
    outRenderers = std::move(captured);
    return !outRenderers.empty();
}

inline void RestoreCarrierRenderers(const Il2Cpp& api, const Unity& unity, int scene,
    std::vector<RendererState>& renderers, bool onMainThread) {
    if (!onMainThread) {
        for (auto& item : renderers) item.renderer.release();
        renderers.clear();
        return;
    }
    for (auto& item : renderers) {
        void* renderer = Target(item.renderer);
        if (unity.Instance(api, renderer) != item.instance) continue;
        void* go = api.Invoke(unity.componentGo, renderer);
        if (unity.SceneOf(api, go) != scene) continue;
        bool enabled = item.enabled;
        void* args[]{&enabled};
        api.Call(unity.setEnabled, renderer, args);
    }
    renderers.clear();
}

} // namespace detail

inline bool InspectPackageFormat(const std::filesystem::path& file, std::string& format, std::string& error) {
    format.clear();
    error.clear();
    std::error_code ec;
    if (file.empty() || !std::filesystem::is_regular_file(file, ec)) {
        error = "PMX 预览文件不存在";
        return false;
    }
    std::ifstream input(file, std::ios::binary);
    if (!input) {
        error = "无法打开 PMX 预览文件";
        return false;
    }
    std::array<char, 8> magic{};
    if (!input.read(magic.data(), magic.size())) {
        error = "PMX 预览文件头不完整";
        return false;
    }
    const std::string tag(magic.data(), magic.size());
    if (tag == "YYB4SOS1") {
        format = tag;
        return true;
    }
    if (tag == "ARPMX001" || tag == "ARPMX002" || tag == "ARPMX003") {
        format = tag;
        return PreviewStream{}.Read(file, error);
    }
    error = "不支持的 PMX 预览格式头";
    return false;
}

class PmxPreviewManager {
    struct PendingSos {
        std::filesystem::path path;
        detail::Clock::time_point deadline;
        std::unique_ptr<sos_stream::Source> source;
        bool primed{};
    };

    struct Slot {
        int actorInstance{}, scene{};
        std::filesystem::path path;
        std::string format;
        std::string state{"loading"};
        std::string error;
        bool paused{};
        std::optional<double> requestedElapsed;
        std::unique_ptr<PendingSos> pendingSos;
        std::unique_ptr<detail::Playback> playback;
        std::vector<detail::RendererState> carrierRenderers;
    };

    detail::Il2Cpp il2cpp_;
    detail::Unity unity_;
    detail::MainThreadFn onMainThread_;
    detail::LogFn log_;
    std::vector<std::unique_ptr<Slot>> slots_;
    std::vector<std::unique_ptr<sos_stream::Source>> retiredSos_;

    void ReapRetired() {
        std::erase_if(retiredSos_, [](const auto& src) { return !src || src->Finished(); });
    }

    void RetireSource(std::unique_ptr<sos_stream::Source> source) {
        if (!source) return;
        source->Stop();
        ReapRetired();
        retiredSos_.push_back(std::move(source));
    }

    Slot* FindSlot(int instance, int scene) {
        for (const auto& s : slots_)
            if (s->actorInstance == instance && s->scene == scene) return s.get();
        return nullptr;
    }

    void CleanupSlot(Slot& slot, bool mainThread) {
        if (slot.pendingSos) {
            RetireSource(std::move(slot.pendingSos->source));
            slot.pendingSos.reset();
        }
        slot.playback.reset();
        detail::RestoreCarrierRenderers(il2cpp_, unity_, slot.scene, slot.carrierRenderers, mainThread);
    }

    bool AttachPlaybackToActor(Slot& slot, void* actor, std::unique_ptr<detail::Playback> next, std::string& error) {
        void* go = il2cpp_.Invoke(unity_.componentGo, actor);
        if (!go || unity_.SceneOf(il2cpp_, go) != slot.scene ||
            unity_.Flag(il2cpp_, unity_.getActive, go) != 1) {
            error = "目标人物 GameObject 不在当前活动场景中";
            return false;
        }
        int renderLayer = -1;
        detail::Handle refMat(nullptr, detail::HandleDeleter{&il2cpp_});
        detail::Handle refRenderer(nullptr, detail::HandleDeleter{&il2cpp_});
        std::vector<detail::RendererState> captured;
        if (!detail::CaptureCarrierRenderers(il2cpp_, unity_, go, slot.scene, captured, renderLayer, refMat, refRenderer)) {
            error = "无法捕获目标人物渲染器";
            return false;
        }
        if (!detail::BuildPlayback(*next, go, renderLayer, detail::Target(refMat), detail::Target(refRenderer), error))
            return false;

        bool disabled = false;
        void* args[]{&disabled};
        for (auto& item : captured) {
            if (!il2cpp_.Call(unity_.setEnabled, detail::Target(item.renderer), args)) {
                detail::RestoreCarrierRenderers(il2cpp_, unity_, slot.scene, captured, true);
                error = "无法隐藏目标人物原生渲染器";
                return false;
            }
        }
        next->started = detail::Clock::now();
        if (next->heldElapsed) {
            next->started -= std::chrono::duration_cast<detail::Clock::duration>(
                std::chrono::duration<double>(*next->heldElapsed));
        }
        slot.carrierRenderers = std::move(captured);
        slot.playback = std::move(next);
        slot.state = slot.playback->paused ? "paused" : "playing";
        slot.error.clear();
        return true;
    }

public:
    void Configure(detail::MainThreadFn onMainThread, detail::LogFn log) {
        onMainThread_ = std::move(onMainThread);
        log_ = std::move(log);
    }

    bool Attach(void* gameAssembly, int actorInstance, int scene, void* actorController,
        const std::filesystem::path& file, std::optional<bool> paused, std::string& error) {
        error.clear();
        if (!onMainThread_ || !onMainThread_()) {
            error = "PMX 挂载必须在 Unity 主线程执行";
            return false;
        }
        if (!actorInstance || !scene || !actorController) {
            error = "目标人物或场景无效";
            return false;
        }
        if (!il2cpp_.Resolve(static_cast<HMODULE>(gameAssembly)) || !unity_.Resolve(il2cpp_, log_)) {
            error = "PMX 预览 Unity 运行时绑定尚未就绪";
            return false;
        }
        std::string format;
        if (!InspectPackageFormat(file, format, error)) return false;

        Detach(actorInstance, scene);
        auto slot = std::make_unique<Slot>();
        slot->actorInstance = actorInstance;
        slot->scene = scene;
        slot->path = file;
        slot->format = format;
        slot->paused = paused.value_or(false);

        if (format == "YYB4SOS1") {
            auto pending = std::make_unique<PendingSos>();
            pending->path = file;
            pending->deadline = detail::Clock::now() + std::chrono::seconds(8);
            pending->source = std::make_unique<sos_stream::Source>(file);
            slot->pendingSos = std::move(pending);
            slot->state = "loading";
            slots_.push_back(std::move(slot));
            if (log_) log_("PMX 流式预览已开始后台预热：instance=" + std::to_string(actorInstance), false);
            return true;
        }

        auto next = std::make_unique<detail::Playback>(il2cpp_, unity_, onMainThread_, log_, &retiredSos_);
        next->scene = scene;
        next->format = format;
        next->paused = slot->paused;
        if (next->paused) next->heldElapsed = 0.0;
        if (!next->stream.Read(file, error)) return false;
        next->sampled.resize(next->stream.vertexCount);

        if (!AttachPlaybackToActor(*slot, actorController, std::move(next), error)) return false;
        slots_.push_back(std::move(slot));
        if (log_) log_("PMX 预览已挂载：instance=" + std::to_string(actorInstance) + " format=" + format, false);
        return true;
    }

    bool Detach(int actorInstance, int scene) {
        const bool mainThread = onMainThread_ && onMainThread_();
        bool removed = false;
        for (auto it = slots_.begin(); it != slots_.end();) {
            if ((*it)->actorInstance == actorInstance && (!scene || (*it)->scene == scene)) {
                CleanupSlot(**it, mainThread);
                it = slots_.erase(it);
                removed = true;
            } else {
                ++it;
            }
        }
        return removed;
    }

    void DetachAll() {
        const bool mainThread = onMainThread_ && onMainThread_();
        for (auto& slot : slots_) CleanupSlot(*slot, mainThread);
        slots_.clear();
    }

    bool Seek(int actorInstance, int scene, std::optional<int> frame, std::optional<double> seconds,
        std::optional<bool> paused, std::string& error) {
        error.clear();
        if (!onMainThread_ || !onMainThread_()) {
            error = "PMX 控制必须在 Unity 主线程执行";
            return false;
        }
        Slot* slot = FindSlot(actorInstance, scene);
        if (!slot) {
            error = "该人物未挂载 PMX 预览";
            return false;
        }
        if (paused) slot->paused = *paused;

        if (!slot->playback) {
            if (slot->state == "error") {
                error = slot->error.empty() ? "PMX 预览处于错误状态" : slot->error;
                return false;
            }
            if (frame) {
                if (*frame < 0) { error = "帧号不能为负"; return false; }
                slot->requestedElapsed = double(*frame) / PreviewStream::FramesPerSecond;
            } else if (seconds) {
                if (!std::isfinite(*seconds) || *seconds < 0.0) { error = "时间参数无效"; return false; }
                slot->requestedElapsed = *seconds;
            }
            return true;
        }

        auto& pb = *slot->playback;
        const auto now = detail::Clock::now();
        double targetElapsed = pb.EffectiveElapsed(now);
        if (frame) {
            if (*frame < 0 || static_cast<uint32_t>(*frame) >= pb.stream.frameCount) {
                error = "帧号超出范围";
                return false;
            }
            targetElapsed = double(*frame) / PreviewStream::FramesPerSecond;
        } else if (seconds) {
            if (!std::isfinite(*seconds) || *seconds < 0.0) {
                error = "时间参数无效";
                return false;
            }
            const double duration = double(pb.stream.frameCount) / PreviewStream::FramesPerSecond;
            targetElapsed = duration > 0.0 ? std::fmod(*seconds, duration) : 0.0;
        }

        pb.paused = slot->paused;
        pb.started = now - std::chrono::duration_cast<detail::Clock::duration>(std::chrono::duration<double>(targetElapsed));
        if (pb.paused) pb.heldElapsed = targetElapsed;
        else pb.heldElapsed.reset();
        slot->state = pb.paused ? "paused" : "playing";

        if (pb.sosSource) {
            pb.sosSeekPending = true;
            if (!pb.StepSos(now)) {
                error = "流式 PMX Seek 失败";
                CleanupSlot(*slot, true);
                slot->state = "error";
                slot->error = error;
                return false;
            }
            return true;
        }
        if (!pb.UploadStatic(targetElapsed)) {
            error = "PMX 网格 Seek 上传失败";
            CleanupSlot(*slot, true);
            slot->state = "error";
            slot->error = error;
            return false;
        }
        return true;
    }

    void Tick(int activeAdmittedScene, const detail::FindActorFn& findActor) {
        ReapRetired();
        if (slots_.empty()) return;
        if (!activeAdmittedScene || !onMainThread_ || !onMainThread_()) {
            if (!activeAdmittedScene) DetachAll();
            return;
        }
        const auto now = detail::Clock::now();
        for (auto it = slots_.begin(); it != slots_.end();) {
            Slot& slot = **it;
            if (slot.scene != activeAdmittedScene) {
                CleanupSlot(slot, true);
                it = slots_.erase(it);
                continue;
            }
            void* actor = findActor ? findActor(slot.actorInstance, slot.scene) : nullptr;
            if (!actor) {
                CleanupSlot(slot, true);
                it = slots_.erase(it);
                continue;
            }
            if (slot.pendingSos) {
                auto& pending = *slot.pendingSos;
                if (now >= pending.deadline) {
                    slot.state = "error";
                    slot.error = "流式 PMX 首帧预热超时";
                    RetireSource(std::move(pending.source));
                    slot.pendingSos.reset();
                    if (log_) log_(slot.error, true);
                    ++it;
                    continue;
                }
                auto& src = *pending.source;
                if (src.Appearance()) {
                    sos_stream::Stamp ignored{};
                    const auto state = src.Stage({{0, 0, 0.0f}, 0.0}, now, ignored);
                    if (state == sos_stream::Status::Ready) {
                        auto next = std::make_unique<detail::Playback>(il2cpp_, unity_, onMainThread_, log_, &retiredSos_);
                        next->scene = slot.scene;
                        next->format = slot.format;
                        next->paused = slot.paused;
                        if (slot.requestedElapsed) {
                            const double duration = double(src.Appearance()->frameCount) / PreviewStream::FramesPerSecond;
                            const double clamped = duration > 0.0 ? std::fmod(*slot.requestedElapsed, duration) : 0.0;
                            next->heldElapsed = clamped;
                            next->sosSeekPending = true;
                        } else if (next->paused) {
                            next->heldElapsed = 0.0;
                        }
                        next->AdoptSos(std::move(pending.source));
                        slot.pendingSos.reset();
                        std::string err;
                        if (!AttachPlaybackToActor(slot, actor, std::move(next), err)) {
                            slot.state = "error";
                            slot.error = err;
                            if (log_) log_("流式 PMX 挂载失败：" + err, true);
                        } else if (log_) {
                            log_("流式 PMX 预览已挂载：instance=" + std::to_string(slot.actorInstance), false);
                        }
                        ++it;
                        continue;
                    }
                    if (state != sos_stream::Status::Pending) {
                        slot.state = "error";
                        slot.error = src.Error().empty() ? "流式 PMX 首帧读取失败" : src.Error();
                        RetireSource(std::move(pending.source));
                        slot.pendingSos.reset();
                        if (log_) log_(slot.error, true);
                        ++it;
                        continue;
                    }
                } else if (!src.Error().empty()) {
                    slot.state = "error";
                    slot.error = src.Error();
                    RetireSource(std::move(pending.source));
                    slot.pendingSos.reset();
                    if (log_) log_(slot.error, true);
                }
                ++it;
                continue;
            }
            if (!slot.playback) {
                ++it;
                continue;
            }
            auto& pb = *slot.playback;
            if (!unity_.IsAlive(il2cpp_, detail::Target(pb.root))) {
                CleanupSlot(slot, true);
                it = slots_.erase(it);
                continue;
            }
            if (pb.paused) {
                if (pb.sosSource && pb.sosSeekPending) {
                    if (!pb.StepSos(now)) {
                        CleanupSlot(slot, true);
                        slot.state = "error";
                        slot.error = "流式 PMX 暂停帧更新失败，已恢复原生人物";
                        if (log_) log_(slot.error, true);
                    }
                }
                ++it;
                continue;
            }
            const bool ok = pb.sosSource ? pb.StepSos(now) : pb.UploadStatic(pb.EffectiveElapsed(now));
            if (!ok) {
                CleanupSlot(slot, true);
                slot.state = "error";
                slot.error = "PMX 网格更新失败，已恢复原生人物";
                if (log_) log_(slot.error, true);
            }
            ++it;
        }
    }

    std::vector<AttachmentStatus> Snapshots() const {
        std::vector<AttachmentStatus> out;
        out.reserve(slots_.size());
        const auto now = detail::Clock::now();
        for (const auto& s : slots_) {
            AttachmentStatus info;
            info.instance = s->actorInstance;
            info.scene = s->scene;
            info.path = PathToUtf8(s->path);
            info.format = s->format;
            info.state = s->state;
            info.error = s->error;
            info.paused = s->paused;
            if (s->playback) {
                info.vertexCount = s->playback->stream.vertexCount;
                info.frameCount = s->playback->stream.frameCount;
                info.currentFrame = s->playback->currentFrame;
                info.elapsed = s->playback->EffectiveElapsed(now);
            }
            out.push_back(std::move(info));
        }
        return out;
    }

    void Shutdown() {
        const bool mainThread = onMainThread_ && onMainThread_();
        for (auto& slot : slots_) CleanupSlot(*slot, mainThread);
        slots_.clear();
        for (auto& src : retiredSos_) {
            if (src) {
                src->Stop();
                src->Join();
            }
        }
        retiredSos_.clear();
    }
};

} // namespace GakuActors::pmx_preview
