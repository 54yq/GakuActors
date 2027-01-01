#include "../src/ExternalCarrier.hpp"
#include <cassert>
using namespace GakuActors;
int wmain(int argc,wchar_t** argv){
    assert(argc==2);
    const std::filesystem::path root(argv[1]);
    const auto bundle=root/"External"/"actor.bundle";
    const Preset plain{"plain","plain","a","a-casl-0000"};
    const Preset skirt{"skirt","skirt","b","b-cstm-0000"};
    const std::vector<Preset> saved{plain,skirt};
    auto resolve=[&]{return ExternalCarrier(plain,"card",bundle,saved).id;};
    assert(std::filesystem::create_directories(root/"External"));
    std::filesystem::create_directories(root/"NativeSkirt"/"1-1");
    auto dir=root/"NativeSkirt";
    std::ofstream(bundle.parent_path()/"card.json")<<R"({"source":"model.fbx"})";
    std::ofstream(dir/"carrier.json")<<R"({"models":{"card":"model.fbx"},"preset":"skirt","body":"b-cstm-0000"})";
    std::ofstream(dir/"index.jsonl")<<R"({"key":"mdl_chr_a-casl-0000_body","skins":[]}
{"key":"mdl_chr_b-cstm-0000_body","skins":[["1-1/mesh.skin"]]})";
    assert(resolve()=="plain");
    std::ofstream(dir/"1-1"/"mesh.skin")<<"sample";
    assert(resolve()=="skirt");
    assert(ExternalCarrier(plain,"",bundle,saved).id=="plain");
    assert(ExternalCarrier(plain,"other",bundle,saved).id=="plain");
    assert(ExternalCarrier(plain,"card",bundle,{}).id=="plain");
    assert(ExternalCarrier(skirt,"card",bundle,saved).id=="skirt");
    std::ofstream(bundle.parent_path()/"card.json")<<R"({"source":"other.fbx"})";
    assert(resolve()=="plain");
    std::ofstream(bundle.parent_path()/"card.json")<<R"({"source":"model.fbx","nativeSkirt":false})";
    assert(resolve()=="plain");
    auto key="scsp_m_dress_0001_test";
    auto model=root/"ExternalModels"/"scsp_look_abc_v1";
    std::filesystem::create_directories(model);
    std::ofstream(model/"SCSP.fbx")<<"sample";
    auto look=[&]{return ExternalCarrier(plain,"scsp_look_abc",bundle,saved).id;};
    auto card=bundle.parent_path()/"scsp_look_abc.json";
    auto source=bundle.parent_path()/"scsp_m_dress_0001_test.json";
    std::ofstream(dir/"carrier.json")<<R"({"models":{"scsp_m_dress_0001_test":"base.fbx"},"preset":"skirt","body":"b-cstm-0000"})";
    std::ofstream(source)<<R"({"game":"SCSP","source":"base.fbx"})";
    Json outfit={{"game","SCSP"},{"jobKey",key},{"source",(model/"SCSP.fbx").generic_string()},
                {"outfit",{{"dress","root/assetbundles/m_dress_0001_test.prefab"}}}};
    std::ofstream(card)<<outfit;
    assert(look()=="plain");
    std::ofstream(model/"dynamics.json")<<R"([{"profile":"SCSP","weightedDrivers":["LeftBackHair1_S"]}])";
    assert(look()=="plain");
    std::ofstream(model/"dynamics.json")<<R"([{"profile":"SCSP","weightedDrivers":["LeftFrontSkirt1_S"]}])";
    assert(look()=="skirt");
    outfit["nativeSkirt"]=false;std::ofstream(card)<<outfit;
    assert(look()=="plain");
    outfit.erase("nativeSkirt");std::ofstream(card)<<outfit;
    std::ofstream(source)<<R"({"game":"SCSP","source":"changed.fbx"})";
    assert(look()=="plain");
    std::ofstream(source)<<R"({"game":"SCSP","source":"base.fbx"})";
    outfit["outfit"]["dress"]="root/assetbundles/m_dress_0001_other.prefab";
    std::ofstream(card)<<outfit;
    assert(look()=="plain");
    const auto rows=Json::parse(R"([{"instance":-123,"externalId":"card"}])");
    assert(MatchesExternal(rows,-123,"card"));
    assert(!MatchesExternal(Json::parse(R"([{"instance":-123,"externalId":"card","wearMask":1}])"),-123,"card"));
    assert(!MatchesExternal(rows,-123,"other")&&!MatchesExternal(rows,-124,"card"));
}
