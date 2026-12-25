#include "TranslatorFit.hpp"
#include "ExternalLiveSurface.hpp"
#include <cassert>
#include <iostream>
#include <chrono>

using namespace GakuActors;
using namespace GakuActors::TranslatorFit;
namespace fs=std::filesystem;

int main(int argc,char** argv){
    auto root=fs::temp_directory_path()/("actor-fit-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if(!fs::create_directory(root))throw std::runtime_error("test directory");
    auto path=root/filename;
    auto write=[&](const std::string& text){
        std::ofstream file(path,std::ios::binary);
        file<<text;
        file.close();
        if(!file)throw std::runtime_error("test write");
    };
    Reader reader;
    const Json card={{"cheekNormal",35},{"source","unchanged.fbx"},{"faceDefRed",191}};
    assert(reader.read(root,"Humanoid").applied.empty()&&!fs::exists(path));
    auto first=reader.read(root,"CGSS");
#ifdef _WIN32
    assert(first.status=="loaded"&&fs::exists(path));
    assert(Json::parse(std::ifstream(path))==initialConfig());
#endif
    if(argc>1)assert(Json::parse(std::ifstream(argv[1]))==initialConfig());
    auto config=initialConfig();
    config["global"]["cheekNormal"]=24;
    config["global"]["lipLimitScale"]=.85;
    config["global"]["castShadows"]=false;
    int value=10;
    for(const auto& source:profiles)config["sources"][source]["cheekNormal"]=value++;
    write("\xef\xbb\xbf"+config.dump());
    auto before=reader.read(root,"PMX");
    assert(before.status=="loaded"&&before.error.empty());
    value=10;
    for(const auto& source:profiles){
        auto view=reader.read(root,source);
        Json copy=card;view.merge(copy);
        assert(view.revision==before.revision&&copy["cheekNormal"]==value++);
        assert(copy["lipLimitScale"]==.85&&copy["castShadows"]==false);
        assert(copy["source"]==card["source"]&&copy["faceDefRed"]==191);
    }
    auto stamp=fs::last_write_time(path);
    config["sources"]["PMX"]["cheekNormal"]=33;
    write("\xef\xbb\xbf"+config.dump());
    fs::last_write_time(path,stamp);
    auto after=reader.read(root,"PMX");
    assert(after.revision>before.revision&&after.applied["cheekNormal"]==33);
    assert(before.applied["cheekNormal"]!=33&&card["cheekNormal"]==35);

    auto reject=[&](const std::string& text){
        write(text);
        auto view=reader.read(root,"PMX");
        assert(view.status=="lastGood"&&!view.error.empty()&&view.applied==after.applied);
        assert(view.revision==after.revision&&reader.read(root,"UMA").applied["cheekNormal"]==14);
    };
    reject("{");
    reject("");
    reject(std::string(65537,' '));
    reject(R"({"version":1,"version":1})");
    reject(R"({"version":2})");
    reject(R"({"version":1,"sources":{"SCSP":{"jawNormalStrength":-0.01}}})");
    reject(R"({"version":1,"sources":{"PMX":{"cheekNormal":15,"cheekNormal":35}}})");
    reject(R"({"version":1,"sources":{"PMX":null}})");
    reject(R"({"version":1,"sources":{"SCPS":{}}})");
    reject(R"({"version":1,"global":{"cheekNormal":25.5}})");
    reject(R"({"version":1,"global":{"castShadows":0}})");
    reject(R"({"version":1,"global":{"skinDefGreen":256}})");
    reject(R"({"version":1,"global":{"source":"file.pmx"}})");
    reject(R"({"version":1,"global":{"lipLimitScale":1e999}})");
    Reader fresh;
    assert(fresh.read(root,"SCSP").status=="defaults"&&fresh.read(root,"PMX").applied.empty());
    assert(fs::file_size(path)>0);
    config["sources"]["PMX"]["cheekNormal"]=nullptr;
    write(config.dump());
    assert(reader.read(root,"PMX").applied["cheekNormal"]==24);
    write(R"({"version":1})");
    auto reset=reader.read(root,"PMX");
    assert(reset.status=="loaded"&&reset.applied.empty());
    write(config.dump());
    assert(reader.read(root,"PMX").applied["cheekNormal"]==24);
    fs::remove(path);
    assert(reader.read(root,"CGSS").applied.empty());
    fs::remove(root);
    std::cout<<"TranslatorFit: "<<rules().size()<<" settings; five profiles, reload, isolation, fallback and reset passed\n";
}
