#pragma once
#if defined(_MSC_VER) && defined(GAKUACTORS_LAYOUT_HASH)
#pragma detect_mismatch("GakuActors.ExternalFbx", GAKUACTORS_LAYOUT_HASH)
#endif
#include <array>
#include <vector>
#include <map>
#include <set>
#include <string>
#include <filesystem>
#include <fstream>
#include <stdexcept>
namespace GakuActors {
using RigPoint=std::array<float,3>;
using RigMatrix=std::array<float,16>;
struct RigWeight { float weight[4]{};int index[4]{}; };
static_assert(sizeof(RigWeight)==32);
struct RigMorph {std::string name;std::vector<RigPoint> delta;};
struct ExternalPart {
    std::string meshName;
    enum class Attachment { None, Wings, Stand };
    Attachment attachment=Attachment::None;
    std::vector<RigPoint> vertices,normals;
    std::vector<std::array<float,2>> uv;
    std::vector<int> triangles;
    std::filesystem::path texture;
    std::vector<RigWeight> skin;
    std::vector<RigMorph> morphs;
    bool neckSurface{};
    std::array<float,4> diffuse{1,1,1,1};
    enum class PmxSurface {Body,Face,Hair,White,Iris,Glint,Detail,Shadow,Skin};
    PmxSurface pmxSurface=PmxSurface::Body;
    std::string authoredName;
    std::string pmxEnglish;
    int pmxSpecular{};
    std::vector<float> pmxEyes;
    struct HeadBinding {float mass,x,z;};
    std::vector<HeadBinding> pmxHead;
    // Only the additional shoulder strain fit can change ownership of an
    // existing collision face. Preserve its classification across mesh cuts,
    // while all animated points continue to use the final skin.
    std::map<size_t,RigWeight> shoulderContact;
    const RigWeight& contactWeights(size_t i)const{
        auto it=shoulderContact.find(i);
        return it==shoulderContact.end()?skin.at(i):it->second;
    }
    void appendSkin(const ExternalPart& source,size_t i){
        if(auto it=source.shoulderContact.find(i);it!=source.shoulderContact.end())
            shoulderContact.emplace(skin.size(),it->second);
        skin.push_back(source.skin.at(i));
    }
};
struct ExternalRig {
    std::string profile;
    bool fixedHair=false;
    std::vector<std::string> bones;
    std::vector<RigPoint> origins;
    std::vector<std::string> parents;
    int x=1,z=1;
    std::vector<ExternalPart> parts;
    size_t parentInfluences{};
};
struct TargetBone { RigMatrix bind; void* transform{}; };
using TargetRig=std::map<std::string,TargetBone>;
struct RigDrapes {
    std::map<RigPoint,std::pair<size_t,float>> ornaments;
    std::set<RigPoint> border;
    std::set<size_t> overlays;
};

struct RigPlan {
    struct Binding {std::string source,parent,target,method;size_t corners;};
    std::vector<Binding> bindings;
    bool fingerRails=false;
    std::string nativeSkirt;
    size_t nativeTransitions{};
    std::array<size_t,3> nativeLayers{};
    std::set<RigPoint> panels;
    RigDrapes drapes;
    bool invertedNormals{};
    std::map<std::string,std::string> secondary;
    std::map<std::string,size_t> weightedTargets;
    std::vector<TargetBone> bones;
    std::vector<std::string> targets;
    size_t dynamic{},fallback{},morphs{},vertices{};
    bool pmxSource=false;
    std::vector<int> pmxMap;
};
ExternalRig ReadExternalRig(const std::filesystem::path& source);
std::vector<ExternalPart> ReadExternalFbx(const std::filesystem::path& source);
void SplitNeckSurface(ExternalRig& rig,const RigPlan& plan);
struct NativeSkirtSkin;
RigPlan FitExternalRig(ExternalRig& rig,const TargetRig& target,const NativeSkirtSkin* native=nullptr);
}
