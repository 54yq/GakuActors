// Included by AttachRiggedFbx. Keep this path opt-in while validating the
// extra pass against the game's render pipeline. CPU cards are unchanged.
auto filePath=source;
filePath.replace_extension(".hair");
if(!std::filesystem::is_regular_file(filePath)){
    driver.report["gpuSurface"]["fallback"]="missing bundle";
}else{
    if(std::filesystem::file_size(filePath)>16*1024*1024)
        throw std::runtime_error("Invalid surface bundle size");
    auto& surface=driver.surface;
    auto ab=klass("AssetBundle");
    auto cached=surfaceBundles_.find(filePath);
    if(cached==surfaceBundles_.end()){
        Pin loaded(*this,require(LoadLocalActorBundle(ab,filePath),"Surface bundle"));
        auto handle=require(newHandle_(loaded.Get(),false),"Surface bundle pin");
        cached=surfaceBundles_.emplace(filePath,SurfaceBundle{handle,0}).first;
    }
    surface.bundle=filePath;
    ++cached->second.users;
    auto bundle=require(handleTarget_(cached->second.handle),"Surface bundle expired");
    auto cloneSurface=[&](const char* address,const char* shaderName){
        Pin name(*this,NewManagedString(address));
        Pin type(*this,require(typeObject_(classType_(materialType)),"Material type"));
        void* args[]{name.Get(),type.Get()};
        Pin original(*this,require(Call(Method(ab,"LoadAsset",2,false,{0x0e,0x12}),bundle,args),address));
        auto shader=require(invoke(original.Get(),"get_shader"),"Surface shader");
        if(Text(shader,"get_name")!=shaderName||!Bool(shader,"get_isSupported"))
            throw std::runtime_error("Unsupported surface shader");
        Pin mat(*this,require(objectNew_(materialType),"Live surface"));
        void* copy[]{original.Get()};Call(materialCtor,mat.Get(),copy);track(mat.Get());
        return mat.Get();
    };
    gpuHair=cloneSurface("livehair","GakuActors/LiveHair");
    float mode=rig.profile=="SCSP"?0.f:rig.profile=="MLTD"?1.f:rig.profile=="CGSS"?2.f:3.f;
    Pin modeName(*this,NewManagedString("_Mode"));
    void* getMode[]{modeName.Get()};
    auto result=require(Call(Method(materialType,"GetFloat",1,false,{0x0e}),gpuHair,getMode),"Hair profile");
    if(*static_cast<float*>(unbox_(result))!=mode)throw std::runtime_error("Mismatched surface profile");
    apply(gpuHair,"_Strength",&reflectionGain,true);
    auto& head=target.at("Head");
    if(rig.profile=="SCSP"){
        auto resource=source;
        resource.replace_extension(".live");
        fieldGpu.load(resource,rig.profile);
        auto hair=std::find_if(parts.begin(),parts.end(),[](auto& p){return HairField::scspSlot(p.meshName)=="fronthair";});
        if(hair==parts.end())throw std::runtime_error("Missing source hairstyle");
        fieldGpu.prepare(rig,*hair,1,1,true);
        surface.origin=EyePoint(head.bind,fieldGpu.fittedCenter);
        float fittedRadius=fieldGpu.radius*fieldGpu.fittedScale;
        apply(gpuHair,"_Radius",&fittedRadius,true);
        float aspect=entry.value("crownAspect",1.f);
        if(!(aspect>=.5f&&aspect<=2.f))throw std::runtime_error("Invalid crownAspect");
        if(ring){
            // Retire the old preset's boost and vertical stretch, preserving custom overrides.
            if(std::abs(aspect-1.72f)<.0001f)aspect=1;
            float gain=ring->data[0]/255.f*(std::abs(reflectionGain-1.2f)<.0001f?1.f:reflectionGain);
            apply(gpuHair,"_Strength",&gain,true);
            driver.report["sourceHairRing"]={{"gain",gain},{"aspect",aspect},{"radius",fittedRadius}};
        }
        apply(gpuHair,"_CrownAspect",&aspect,true);
        apply(gpuHair,"_NoiseScale",&fieldGpu.scale,true);
        apply(gpuHair,"_NoiseBias",&fieldGpu.bias,true);
        if(entry.value("liveEyeGpu",false))gpuEye=cloneSurface("liveeye","GakuActors/LiveEye");
    }
    if(rig.profile=="UMA"&&entry.value("liveEyeGpu",false))
        gpuEye=cloneSurface("liveeye","GakuActors/LiveEye");
    surface.head=pin(head.transform);
    surface.material=pin(gpuHair);
    surface.key=pin(require(NewManagedString("_HeadInverse"),"Head matrix key"));
    surface.inverse=require(On(head.transform,"get_worldToLocalMatrix"),"Head inverse");
    surface.set=require(Method(materialType,"SetMatrix",2,false,{0x0e,0x11}),"Material.SetMatrix");
    if(fromType_(result_(surface.inverse))!=matrixClass||fromType_(param_(surface.set,1))!=matrixClass)
        throw std::runtime_error("Surface matrix type mismatch");
    TickSurface(surface);
    if(surface.failed)throw std::runtime_error("Surface transform unavailable");
    driver.report["gpuSurface"]={{"center",surface.origin},{"matched",fieldGpu.matched},{"profile",rig.profile},
        {"scale",fieldGpu.fittedScale},{"fitError",fieldGpu.fitError}};
}
