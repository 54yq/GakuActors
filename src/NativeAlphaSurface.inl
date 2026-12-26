// Included in AttachRiggedFbx before fabric duplication and shell generation.
// Older SCSP cards have mesh/atlas bindings but no per-material state.
// Keep the shared dress bundle independent of per-model eye and hair assets.
void* dressTemplate=nullptr;
if(needsDress)try{
    auto path=externalBundle.parent_path().parent_path()/"Import"/"scspdress.bundle";
    auto ab=klass("AssetBundle");
    auto cached=surfaceBundles_.find(path);
    if(cached==surfaceBundles_.end()){
        if(std::filesystem::file_size(path)>16*1024*1024)throw std::runtime_error("Dress bundle size");
        Pin loaded(*this,require(LoadLocalActorBundle(ab,path),"Dress bundle"));
        auto handle=require(newHandle_(loaded.Get(),false),"Dress bundle pin");
        cached=surfaceBundles_.emplace(path,SurfaceBundle{handle,0}).first;
    }
    driver.surface.dressBundle=path;
    ++cached->second.users;
    auto bundle=require(handleTarget_(cached->second.handle),"Dress bundle expired");
    Pin name(*this,NewManagedString("scspdress"));
    Pin type(*this,require(typeObject_(classType_(materialType)),"Material type"));
    void* args[]{name.Get(),type.Get()};
    auto mat=require(Call(Method(ab,"LoadAsset",2,false,{0x0e,0x12}),bundle,args),"Dress material");
    pin(mat);
    auto shader=require(invoke(mat,"get_shader"),"Dress shader");
    if(Text(shader,"get_name")!="GakuActors/ScspDress"||!Bool(shader,"get_isSupported"))
        throw std::runtime_error("Unsupported dress shader");
    dressTemplate=mat;
}catch(...){driver.report["dressFallback"]=true;}
void* alphaShader=nullptr;
std::map<std::filesystem::path,bool> alphaCache;
auto alphaSurface=[&](const std::filesystem::path& path,bool dress,bool authored){
    if(!dress&&!gpuEye&&!alphaShader){
        Pin key(*this,NewManagedString("Unlit/Transparent"));
        void* args[]{key.Get()};
        auto find=Method(klass("Shader"),"Find",1,true,{0x0e});
        auto shader=find?Call(find,nullptr,args):nullptr;
        if(!shader||!Bool(shader,"get_isSupported")){
            driver.report["alphaFallback"].push_back(textureName(path));
            return false;
        }
        pin(shader);
        alphaShader=shader;
    }
    // Preserve explicit blending even on nearly binary accessory textures.
    if(authored)return true;
    if(auto it=alphaCache.find(path);it!=alphaCache.end())return it->second;
    auto& accepted=alphaCache[path];
    auto size=std::filesystem::file_size(path);
    if(!size||size>32*1024*1024)throw std::runtime_error("Texture size");
    std::vector<unsigned char> bytes(size);
    if(!std::ifstream(path,std::ios::binary).read(reinterpret_cast<char*>(bytes.data()),size))
        throw std::runtime_error("Texture read failed");
    Pin data(*this,array(Class("System","Byte"),bytes));
    Pin tex(*this,require(objectNew_(texType),"Alpha texture"));
    int dim=2;void* dims[]{&dim,&dim};
    Call(Method(texType,".ctor",2,false,{8,8}),tex.Get(),dims);track(tex.Get());
    void* args[]{tex.Get(),data.Get(),&no};
    auto ok=require(Call(load,nullptr,args),"Alpha decode");
    if(!*static_cast<bool*>(unbox_(ok)))throw std::runtime_error("Invalid alpha texture");
    int w=Int(tex.Get(),"get_width"),h=Int(tex.Get(),"get_height");
    if(w>0&&h>0&&int64_t(w)*h<=4096*4096){
        Pin rgba(*this,invoke(tex.Get(),"GetPixels32"));
        if(rgba.Get()&&arrayLength_(rgba.Get())==uintptr_t(w)*h)
            accepted=SurfaceFit::softAlpha(reinterpret_cast<unsigned char*>(arrayData(rgba.Get())),size_t(w)*h);
    }
    void* finish[]{&yes,&yes};invoke(tex.Get(),"Apply",2,finish);
    if(accepted)textures.try_emplace(path,tex.Get());
    return accepted;
};
