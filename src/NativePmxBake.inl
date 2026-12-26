// Diagnostic use only. Keep a single decoded source while the actor is
// present. The request can select a renderer, never a file or a vertex value.
struct PmxProbe {
    int instance{};
    std::vector<ExternalPart> parts;
} pmxProbe_;
const ExternalPart& PmxProbePart(int instance,int renderer,size_t index){
    auto& report=externalDrivers_.at(instance).report;
    auto& layer=report.at("shadowParts").at(index);
    if(report.at("profile")!="PMX"||layer.at("rendererId")!=renderer)
        throw std::runtime_error("PMX part changed");
    if(pmxProbe_.instance!=instance){
        auto id=report.at("externalId").get<std::string>();
        auto manifest=externalBundle.parent_path()/(id+".json");
        if(externalBundle.empty()||manifest.parent_path()!=externalBundle.parent_path()||
           std::filesystem::file_size(manifest)>65536)throw std::runtime_error("Bad PMX entry");
        auto entry=Json::parse(std::ifstream(manifest));
        auto path=std::filesystem::u8path(entry.at("source").get<std::string>());
        if(!path.is_absolute()||path.native().starts_with(L"\\\\")||_wcsicmp(path.extension().c_str(),L".pmx"))
            throw std::runtime_error("Expected local PMX");
        pmx_model::TextureBudget budget;
        pmx_model::SourceTables tables;
        ExternalRig raw;
        pmx_model::readMesh(path,nullptr,budget,&tables,&raw);
        if(tables.skinTypes[3]||tables.skinTypes[4])throw std::runtime_error("Only BDEF is supported");
        pmxProbe_={instance,std::move(raw.parts)};
    }
    auto& p=pmxProbe_.parts.at(index);
    if(layer.at("mesh")!=p.authoredName||p.vertices.empty()||p.vertices.size()!=p.skin.size())
        throw std::runtime_error("Invalid PMX source partition");
    return p;
}
void PmxProbeMesh(void* mesh,const ExternalPart& part,const std::map<int,int>& palette){
    auto upload=[&](const char* name,const char* setter,const auto& values){
        auto cls=Class("UnityEngine",name);
        uint32_t align{};
        if(!cls||valueSize_(cls,&align)!=sizeof(values[0]))throw std::runtime_error("PMX probe ABI");
        Pin data(*this,arrayNew_(cls,values.size()));
        if(!data.Get())throw std::runtime_error("PMX probe allocation");
        std::memcpy(static_cast<char*>(data.Get())+4*sizeof(void*),values.data(),values.size()*sizeof(values[0]));
        void* args[]{data.Get()};Call(On(mesh,setter,1),mesh,args);
    };
    if(part.vertices.size()>65535){
        int format=1;void* a[]{&format};Call(On(mesh,"set_indexFormat",1),mesh,a);
    }
    upload("Vector3","set_vertices",part.vertices);
    auto integer=Class("System","Int32");
    if(!integer||part.triangles.size()!=part.vertices.size())throw std::runtime_error("Invalid PMX triangles");
    Pin triangles(*this,arrayNew_(integer,part.triangles.size()));
    if(!triangles.Get())throw std::runtime_error("PMX triangles");
    std::memcpy(static_cast<char*>(triangles.Get())+4*sizeof(void*),part.triangles.data(),sizeof(int)*part.triangles.size());
    void* faces[]{triangles.Get()};Call(On(mesh,"set_triangles",1),mesh,faces);
    auto weights=part.skin;
    for(auto& w:weights)for(int i=0;i<4;++i)
        w.index[i]=w.weight[i]>0?palette.at(w.index[i]):0;
    upload("BoneWeight","set_boneWeights",weights);
    for(auto& shape:part.morphs){
        if(shape.delta.size()!=part.vertices.size())throw std::runtime_error("PMX probe shape length");
        Pin name(*this,NewManagedString(shape.name.c_str()));
        Pin delta(*this,arrayNew_(Class("UnityEngine","Vector3"),shape.delta.size()));
        if(!name.Get()||!delta.Get())throw std::runtime_error("PMX probe shape");
        std::memcpy(static_cast<char*>(delta.Get())+4*sizeof(void*),shape.delta.data(),sizeof(RigPoint)*shape.delta.size());
        float at=100.f;void* a[]{name.Get(),&at,delta.Get(),nullptr,nullptr};
        Call(On(mesh,"AddBlendShapeFrame",5),mesh,a);
    }
    Call(On(mesh,"RecalculateBounds"),mesh);
}
