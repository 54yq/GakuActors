#include "NativePmxBake.inl"
// A disposable renderer uses the imported mesh's actual vertex order,
// blend shapes and bone weights. Identity transforms let the supplied
// skin matrices replace bind poses without writing to a live skeleton.
Json BakePose(int instance,int renderer,void* source,void* output,const void* bake,const void* destroy,const Json& pose){
    Json details={{"space","pose"}};
    auto unity=Class("UnityEngine","Object"),goType=Class("UnityEngine","GameObject");
    auto skinned=Class("UnityEngine","SkinnedMeshRenderer");
    if(!goType||!unity||!skinned)throw std::runtime_error("Missing pose types");
    auto require=[](void* obj){if(!obj)throw std::runtime_error("Missing pose object");return obj;};
    auto set=[&](void* o,const char* name,void* v){void* args[]{v};Call(On(o,name,1),o,args);};
    auto release=[&](void* o){void* args[]{o};Call(destroy,nullptr,args);};
    auto& groups=pose.at("groups");
    auto& morphs=pose.at("morphs");
    if(!groups.is_array()||groups.empty()||!morphs.is_object()||morphs.size()>64)
        throw std::runtime_error("Bad pose");
    const ExternalPart* raw=nullptr;
    std::map<int,int> palette;
    if(pose.contains("pmx")){
        if(pose.contains("contact"))throw std::runtime_error("Cannot mix PMX and carrier pose");
        raw=&PmxProbePart(instance,renderer,pose.at("pmx").get<size_t>());
        for(auto& w:raw->skin)for(int i=0;i<4;++i)if(w.weight[i]>0)palette.emplace(w.index[i],0);
        int id=0;
        for(auto& [key,index]:palette)index=id++;
        if(id>512)throw std::runtime_error("PMX palette too large");
        details["space"]="pmx";
        details["sourceCount"]=raw->vertices.size();
    }
    Pin original(*this,require(raw?arrayNew_(require(Class("UnityEngine","Matrix4x4")),palette.size()):
        Call(On(source,"get_bindposes"),source)));
    auto n=arrayLength_(original.Get());
    if(!n||n>512)throw std::runtime_error("Unsupported bone count");
    const RenderBonePalette* renderPalette=nullptr;
    PmxStageDriver* stage=nullptr;
    const pmx_model::Skin::Part* stream=nullptr;
    std::vector<RigPoint> contactOffsets;
    if(!raw){
        auto driver=externalDrivers_.find(instance);
        if(driver!=externalDrivers_.end()){
            auto& pstage=driver->second.pmx;
            if(auto it=pstage.streams.find(renderer);it!=pstage.streams.end()){
                if(pstage.failed||handleTarget_(it->second.mesh)!=source||n!=1||pstage.count>512)
                    throw std::runtime_error("PMX renderer state changed");
                stage=&pstage;
                stream=&it->second.part;
                details["pmxBdef"]=true;
            }
            auto p=driver->second.renderPalettes.find(renderer);
            if(p!=driver->second.renderPalettes.end())renderPalette=&p->second;
        }
    }
    const auto poseCount=stage?stage->count:renderPalette?renderPalette->fullCount:n;
    if(renderPalette&&(renderPalette->source.size()!=n||poseCount<=n||poseCount>512))
        throw std::runtime_error("Pose palette mismatch");
    // Validate all source matrices. Contact replay can use bones that
    // contribute no positive weights to this particular render mesh.
    std::vector<RigMatrix> skin(poseCount);
    std::vector<bool> seen(poseCount);
    for(auto& g:groups){
        auto& m=g.at(0);auto& ids=g.at(1);
        if(!m.is_array()||!ids.is_array())throw std::runtime_error("Bad pose group");
        RigMatrix a{};
        if(raw&&m.size()==12){
            for(int i=0;i<12;++i)a[i+i/3]=m[i].get<float>();
            a[15]=1;
        }else if(m.size()==16)a=m.get<RigMatrix>();
        else throw std::runtime_error("Bad pose matrix");
        for(float x:a)if(!std::isfinite(x)||std::abs(x)>(raw?200:20))throw std::runtime_error("Pose out of range");
        if(a[3]||a[7]||a[11]||a[15]!=1)throw std::runtime_error("Non-affine pose");
        for(auto& id:ids){
            if(!id.is_number_integer()||id.get<double>()<0||id.get<double>()>=poseCount||seen[id.get<size_t>()])
                throw std::runtime_error("Invalid pose index");
            auto i=id.get<size_t>();seen[i]=true;skin[i]=a;
        }
    }
    if(std::find(seen.begin(),seen.end(),false)!=seen.end())throw std::runtime_error("Missing pose index");
    Pin go(*this,require(objectNew_(goType)));
    Call(Method(goType,".ctor",0,false),go.Get());
    try{
        Pin type(*this,require(typeObject_(classType_(skinned))));
        void* args[]{type.Get()};
        Pin r(*this,require(Call(Method(goType,"AddComponent",1,false,{0x12}),go.Get(),args)));
        bool off=false;set(r.Get(),"set_enabled",&off);
        void* src[]{source};
        Pin mesh(*this,require(raw?objectNew_(require(Class("UnityEngine","Mesh"))):
            Call(Method(unity,"Instantiate",1,true,{0x12}),nullptr,src)));
        if(raw)Call(On(mesh.Get(),".ctor"),mesh.Get());
        if(mesh.Get()==source)throw std::runtime_error("Mesh clone failed");
        try{
            auto transform=Class("UnityEngine","Transform");
            Pin bones(*this,require(arrayNew_(transform,n)));
            auto setter=Method(objectClass_(bones.Get()),"SetValue",2,false,{0x1c,8});
            auto root=require(Call(On(go.Get(),"get_transform"),go.Get()));
            for(int i=0;i<int(n);++i){
                void* a[]{root,&i};Call(setter,bones.Get(),a);
            }
            if(pose.contains("contact")){
                auto it=externalDrivers_.find(instance);
                if(it==externalDrivers_.end())throw std::runtime_error("Missing external driver");
                bool solve=pose.at("contact").get<bool>();
                details["contact"]=solve;
                details["solver"]="static";
                // Do not accidentally inherit the live pose's cloth offsets.
                // Read the same rest points as PublishCloth and work on an
                // independent copy. No handles are written back or released.
                auto replay=[&](const auto& solver,const char* name){
                    for(auto& panel:solver.parts)if(panel.mesh&&handleTarget_(panel.mesh)==source){
                        if(solver.failed||solver.used.empty()||details["solver"]!="static")
                            throw std::runtime_error("Invalid contact binding");
                        Pin verts(*this,require(Call(On(mesh.Get(),"get_vertices"),mesh.Get())));
                        if(arrayLength_(verts.Get())!=panel.count)throw std::runtime_error("Contact layout mismatch");
                        auto data=static_cast<char*>(verts.Get())+4*sizeof(void*);
                        std::vector<RigPoint> offsets;
                        if(solve){
                            auto worker=solver;
                            worker.lastField.clear();
                            worker.lastBody.clear();
                            for(auto k:worker.used)worker.skin.at(k)=skin.at(k);
                            worker.solve();
                            offsets=std::move(worker.offset);
                        }
                        for(auto [j,i]:panel.links){
                            if(j>=panel.count)throw std::runtime_error("Contact vertex mismatch");
                            if(stage){
                                contactOffsets.resize(panel.count);
                                if(solve)contactOffsets[j]=offsets.at(i);
                                continue;
                            }
                            auto v=solver.cloth.at(i).rest;
                            if(solve)v=solver.add(v,offsets.at(i));
                            std::memcpy(data+j*sizeof(v),v.data(),sizeof(v));
                        }
                        if(!stage)set(mesh.Get(),"set_vertices",verts.Get());
                        details["solver"]=name;
                        details["links"]=panel.links.size();
                    }
                };
                replay(it->second.strands,"strands");
                replay(it->second.cloth,"cloth");
                replay(it->second.tensile,"panel");
            }
            // Gather only after full-space contact evaluation.
            if(renderPalette)skin=renderPalette->gather(skin);
            // Unity returns a copy of the Matrix4x4[] value array.
            auto expected=stage?&pmx_model::Stage::eye:static_cast<const RigMatrix*>(skin.data());
            if(!stage)std::memcpy(static_cast<char*>(original.Get())+4*sizeof(void*),expected,n*sizeof(RigMatrix));
            set(mesh.Get(),"set_bindposes",original.Get());
            if(raw)PmxProbeMesh(mesh.Get(),*raw,palette);
            Pin actual(*this,require(Call(On(mesh.Get(),"get_bindposes"),mesh.Get())));
            if(arrayLength_(actual.Get())!=n)throw std::runtime_error("Bind count changed");
            auto binds=reinterpret_cast<const float*>(static_cast<char*>(actual.Get())+4*sizeof(void*));
            float peak=0;
            for(size_t i=0;i<n*16;++i){
                if(!std::isfinite(binds[i]))throw std::runtime_error("Invalid bind");
                peak=std::max(peak,std::abs(binds[i]-expected[i/16][i%16]));
            }
            details["bindMaxAbs"]=peak;
            details["bindCount"]=poseCount;
            if(renderPalette||stage)details["renderBindCount"]=n;
            set(r.Get(),"set_sharedMesh",mesh.Get());set(r.Get(),"set_bones",bones.Get());
            for(auto& [name,weight]:morphs.items()){
                float amount=weight.get<float>()*100.f;
                if(!(amount>=0&&amount<=100))throw std::runtime_error("Bad morph weight");
                Pin label(*this,NewManagedString(name.c_str()));
                void* a[]{label.Get()};
                auto box=require(Call(On(mesh.Get(),"GetBlendShapeIndex",1),mesh.Get(),a));
                int index=*static_cast<int*>(unbox_(box));
                if(index<0)continue;
                void* b[]{&index,&amount};Call(On(r.Get(),"SetBlendShapeWeight",2),r.Get(),b);
                void* read[]{&index};
                if(auto method=On(r.Get(),"GetBlendShapeWeight",1)){
                    auto applied=require(Call(method,r.Get(),read));
                    details["weights"][name]=*static_cast<float*>(unbox_(applied));
                }else details["weights"][name]=nullptr;
            }
            if(stage){
                // The same evaluator and the same streams as the live actor.
                // Supply only the requested pose and the independent contact
                // result. No MMD vertex or world-space sample enters the bake.
                std::map<std::string,float> shapes;
                if(details.contains("weights"))for(auto& [key,value]:details["weights"].items())
                    shapes[key]=value.get<float>()/100.f;
                auto motion=stage->skin.motion(stage->stage,skin);
                Pin data(*this,require(Call(On(mesh.Get(),"get_vertices"),mesh.Get())));
                if(arrayLength_(data.Get())!=stream->source.size())throw std::runtime_error("PMX stream changed");
                auto points=reinterpret_cast<RigPoint*>(static_cast<char*>(data.Get())+4*sizeof(void*));
                stage->skin.draw(*stream,motion,skin,stage->stage.hips,shapes,contactOffsets,points);
                set(mesh.Get(),"set_vertices",data.Get());
            }
            void* a[]{output};Call(bake,r.Get(),a);
        }catch(...){release(mesh.Get());throw;}
        release(mesh.Get());
    }catch(...){release(go.Get());throw;}
    release(go.Get());
    return details;
}
