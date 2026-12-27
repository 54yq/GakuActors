// Explicit diagnostic requests only. Count references without rooting each
// object or retaining the result arrays across frames. Never force a GC.
Json MemorySample(){
    Json result={{"frameRoots",frameRoots_.size()}};
    auto profiler=Class("UnityEngine.Profiling","Profiler");
    for(auto key:{"GetTotalAllocatedMemoryLong","GetTotalReservedMemoryLong",
                  "GetTotalUnusedReservedMemoryLong","GetMonoHeapSizeLong",
                  "GetMonoUsedSizeLong","GetAllocatedMemoryForGraphicsDriver"}){
        auto m=profiler?Method(profiler,key,0,true):nullptr;
        if(!m||typeCode_(result_(m))!=0x0a)continue;
        if(auto v=Call(m,nullptr))result[key]=*static_cast<int64_t*>(unbox_(v));
    }
    auto resources=Class("UnityEngine","Resources");
    auto find=resources?Method(resources,"FindObjectsOfTypeAll",1,true,{0x12}):nullptr;
    if(find)for(auto key:{"Material","Mesh","RenderTexture","Texture2D","AnimationClip",
                         "GameObject","AudioClip","Camera","ScriptableObject"}){
        auto klass=Class("UnityEngine",key);
        if(!klass)continue;
        Pin type(*this,typeObject_(classType_(klass)));void* args[]{type.Get()};
        Pin array(*this,Call(find,nullptr,args));
        if(array.Get())result["counts"][key]=arrayLength_(array.Get());
    }
    return result;
}

// On-demand, shared meshes only. Capture the prop transform and its
// readable surface, or local bounds when Unity has released the CPU copy.
Json GripObjects(){
    Json out;
    auto get=[&](void* obj,const char* name){
        auto fn=obj?On(obj,name):nullptr;
        return fn?Call(fn,obj):nullptr;
    };
    auto values=[&](void* obj,const char* name,int count)->Json{
        Pin box(*this,get(obj,name));uint32_t align{};
        auto p=box.Get();
        if(!p||valueSize_(objectClass_(p),&align)!=count*4)return nullptr;
        auto v=static_cast<float*>(unbox_(p));
        return std::vector<float>(v,v+count);
    };
    auto camera=Method(Class("UnityEngine","Camera"),"get_main",0,true);
    if(camera){
        Pin cam(*this,Call(camera));
        out["view"]=values(cam.Get(),"get_worldToCameraMatrix",16);
        out["projection"]=values(cam.Get(),"get_projectionMatrix",16);
    }
    out["meshes"]=Json::array();
    for(auto type:{"MeshFilter","SkinnedMeshRenderer"})for(auto obj:Objects(Class("UnityEngine",type))){
        auto go=GameObject(obj);
        if(!go||!Bool(go,"get_activeInHierarchy")||!SceneOf(go))continue;
        Pin mesh(*this,get(obj,"get_sharedMesh"));if(!mesh.Get())continue;
        auto name=Text(mesh.Get(),"get_name"),node=Text(go,"get_name");
        Pin tr(*this,get(obj,"get_transform"));
        auto bounds=values(mesh.Get(),"get_bounds",6);
        if(!bounds.is_array())continue;
        auto label=name+" "+node;for(auto& c:label)c=char(std::tolower((unsigned char)c));
        bool mic=label.find("mic")!=std::string::npos||label.find("マイク")!=std::string::npos;
        auto size=std::max({bounds[3].get<float>(),bounds[4].get<float>(),bounds[5].get<float>()});
        if(!mic&&(size<.055f||size>.32f))continue;
        Json j={{"mesh",name},{"node",node},{"bounds",bounds},{"world",values(tr.Get(),"get_localToWorldMatrix",16)},
                {"readable",Bool(mesh.Get(),"get_isReadable")}};
        if(mic&&j["readable"]==true&&Int(mesh.Get(),"get_vertexCount")<=30000){
            Pin data(*this,get(mesh.Get(),"get_vertices"));
            if(data.Get()&&arrayLength_(data.Get())<=30000){
                auto start=reinterpret_cast<float*>(static_cast<char*>(data.Get())+4*sizeof(void*));
                j["vertices"]=std::vector<float>(start,start+3*arrayLength_(data.Get()));
            }
        }
        out["meshes"].push_back(std::move(j));
    }
    return out;
}

// On-demand, main-thread observation only. Never access Renderer.material(s):
// those getters instantiate materials and would change the object under test.
#include "NativePoseBake.inl"
Json InspectActorRender(int instance,int offset,int limit,bool geometry,int meshId=0,const Json& indices=Json{},const Json& pose=Json{}){
    if(!Ready())throw std::runtime_error("Unity unavailable");
    void* actor=nullptr;
    for(auto obj:Objects(Class("Campus.Common","CampusActorController")))
        if(Int(obj,"GetInstanceID")==instance){actor=obj;break;}
    if(!actor)throw std::runtime_error("Actor left the scene");
    auto children=[&](void* type)->void*{
        if(!type)return nullptr;
        Pin t(*this,typeObject_(classType_(type)));bool inactive=true;
        void* args[]{t.Get(),&inactive};
        return Call(Method(objectClass_(actor),"GetComponentsInChildren",2,false,{0x12,2}),actor,args);
    };
    auto entries=[](void* a){return reinterpret_cast<void**>(static_cast<char*>(a)+4*sizeof(void*));};
    auto get=[&](void* obj,const char* prop)->void*{
        auto fn=On(obj,prop);return fn?Call(fn,obj):nullptr;
    };
    auto scalar=[&](void* box)->Json{
        if(!box)return nullptr;
        auto type=objectClass_(box);uint32_t align{};
        auto n=valueSize_(type,&align);
        auto data=unbox_(box);
        if(type==Class("System","Boolean")&&n==1)return *static_cast<bool*>(data);
        if(n==4){
            if(type==Class("System","Single"))return *static_cast<float*>(data);
            if(type==Class("System","UInt32"))return *static_cast<uint32_t*>(data);
            return *static_cast<int*>(data);
        }
        if(n==16||n==12||n==64){
            Json v=Json::array();for(int i=0;i<n/4;i++)v.push_back(static_cast<float*>(data)[i]);
            return v;
        }
        return nullptr;
    };
    auto tag=[&](void* obj)->Json{
        if(!obj)return nullptr;
        return Json{{"id",Int(obj,"GetInstanceID")},{"name",Text(obj,"get_name")}};
    };
    auto landmarks=[&](int id,size_t count)->const RenderLandmarks*{
        auto driver=externalDrivers_.find(instance);
        if(driver==externalDrivers_.end())return nullptr;
        const auto& maps=driver->second.renderLandmarks;
        auto it=maps.find(id);
        if(it==maps.end())return nullptr;
        if(it->second.vertexCount!=count)throw std::runtime_error("SCSP mesh layout changed");
        return &it->second;
    };
    auto readName=[&](void* obj,const char* fn,const char* key)->void*{
        if(!obj)return nullptr;
        auto m=Method(objectClass_(obj),fn,1,false,{0x0e});
        if(!m)return nullptr;
        Pin name(*this,NewManagedString(key));void* args[]{name.Get()};
        return Call(m,obj,args);
    };
    auto shader=Class("UnityEngine","Shader");
    auto time=Class("UnityEngine","Time");
    auto frame=[&]()->Json{
        auto m=time?Method(time,"get_frameCount",0,true):nullptr;
        return m?scalar(Call(m)):Json(nullptr);
    };
    Json out={{"actor",tag(actor)},{"frame",frame()},{"scene",SceneOf(GameObject(actor))},
              {"renderers",Json::array()},{"offset",offset},{"shadowGroups",Json::array()}};
    if(meshId){
        const bool liveFull=pose.is_object()&&pose.contains("liveFull");
        if(liveFull&&(pose.size()!=1||!pose.at("liveFull").get<bool>()))
            throw std::runtime_error("Invalid live PMX request");
        const bool live=pose.is_null()||liveFull;
        if(live){
            if(!out["frame"].is_number_integer()||out["frame"].get<int>()<0)
                throw std::runtime_error("Missing render frame");
            auto it=externalDrivers_.find(instance);
            if(it!=externalDrivers_.end()){
                const auto& pmxState=it->second.pmx;
                if(!pmxState.proxies.empty()&&(pmxState.failed||!pmxState.timing.rendered(out["frame"].get<int>())))
                    throw std::runtime_error("PMX pose not committed for render frame");
                const auto& poseState=it->second.sourcePose;
                if(!poseState.links.empty()&&(poseState.failed||!poseState.timing.rendered(out["frame"].get<int>())))
                    throw std::runtime_error("External pose not committed for render frame");
            }
        }
        Pin all(*this,children(Class("UnityEngine","Renderer")));
        if(!all.Get()||offset<0||uintptr_t(offset)>=arrayLength_(all.Get()))throw std::runtime_error("Renderer absent");
        Pin r(*this,entries(all.Get())[offset]);
        auto skinned=Class("UnityEngine","SkinnedMeshRenderer");
        if(!r.Get()||!skinned||!assignable_(skinned,objectClass_(r.Get())))throw std::runtime_error("Not skinned");
        Pin source(*this,get(r.Get(),"get_sharedMesh"));
        if(!source.Get()||Int(source.Get(),"GetInstanceID")!=meshId)throw std::runtime_error("Mesh changed");
        // Both complete readback modes require an imported PMX renderer.
        // Live requests never enter the isolated pose replay path.
        const bool full=liveFull||(pose.is_object()&&pose.value("allVertices",false));
        if(full){
            auto it=externalDrivers_.find(instance);
            if(it==externalDrivers_.end()||it->second.report.at("profile")!="PMX"||
               (liveFull?it->second.pmx.proxies.empty():(pose.contains("contact")==pose.contains("pmx"))))
                throw std::runtime_error("Expected PMX bake");
            const auto& layers=it->second.report.at("shadowParts");
            int renderer=Int(r.Get(),"GetInstanceID");
            if(!renderer||!layers.is_array()||std::none_of(layers.begin(),layers.end(),[&](const Json& layer){
                return layer.at("rendererId")==renderer;
            }))throw std::runtime_error("Not a PMX renderer");
        }
        int count=Int(source.Get(),"get_vertexCount");
        if(count<=0||count>250000)throw std::runtime_error("Mesh size unsupported");
        const auto* ids=landmarks(meshId,count);
        for(const auto& index:indices)if(index.get<unsigned>()>=(ids?ids->indices.size():size_t(count)))
            throw std::runtime_error("Vertex outside mesh");
        auto meshType=Class("UnityEngine","Mesh");
        auto bake=Method(skinned,"BakeMesh",1,false,{0x12});
        auto destroy=Method(Class("UnityEngine","Object"),"Destroy",1,true,{0x12});
        auto ctor=meshType?Method(meshType,".ctor",0,false):nullptr;
        if(!bake||!destroy||!ctor)throw std::runtime_error("BakeMesh unavailable");
        Pin temp(*this,objectNew_(meshType));
        if(!temp.Get())throw std::runtime_error("Mesh allocation failed");
        Call(ctor,temp.Get());
        auto release=[&]{void* args[]{temp.Get()};Call(destroy,nullptr,args);};
        try{
            // The one-argument overload leaves scale to the renderer transform.
            Json details;
            if(live){
                void* args[]{temp.Get()};Call(bake,r.Get(),args);
            }else details=BakePose(instance,Int(r.Get(),"GetInstanceID"),source.Get(),temp.Get(),bake,destroy,pose);
            if(details.contains("sourceCount")){
                int total=details.at("sourceCount").get<int>();
                if(total<=0||total>count||count>2*total)throw std::runtime_error("Source mesh size");
                count=total;
                for(auto& i:indices)if(i.get<unsigned>()>=unsigned(count))throw std::runtime_error("Source index");
            }
            Pin positions(*this,get(temp.Get(),"get_vertices"));
            auto matrix=scalar(get(get(r.Get(),"get_transform"),"get_localToWorldMatrix"));
            if(!positions.Get()||arrayLength_(positions.Get())!=uintptr_t(count)||matrix.size()!=16)
                throw std::runtime_error("BakeMesh result mismatch");
            auto m=matrix.get<std::array<float,16>>();
            if(!live)m={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            auto p=reinterpret_cast<const float*>(entries(positions.Get()));
            Json points=Json::array();
            for(const auto& index:indices){
                auto i=index.get<unsigned>();
                auto v=p+3*(ids?ids->lookup(i):i);
                std::array<float,3> w{};
                for(int i=0;i<3;++i){
                    w[i]=m[i]*v[0]+m[4+i]*v[1]+m[8+i]*v[2]+m[12+i];
                    if(!std::isfinite(w[i]))throw std::runtime_error("Invalid baked coordinate");
                }
                points.push_back(w);
            }
            out["baked"]={{"renderer",tag(r.Get())},{"meshId",meshId},{"vertexCount",ids?int(ids->indices.size()):count},
                          {"indices",indices},{"world",std::move(points)}};
            if(full){
                // Windows Vector3[] is little-endian xyz float32. 250000 points
                // occupy 4000000 base64 bytes, leaving room below the 4 MiB cap.
                static_assert(sizeof(float)==4);
                for(int i=0;i<3*count;++i)if(!std::isfinite(p[i]))
                    throw std::runtime_error("Invalid baked coordinate");
                out["baked"]["positionsF32LE"]=ThumbnailBase64(
                    reinterpret_cast<const unsigned char*>(p),size_t(count)*3*sizeof(float));
            }
            if(!live)out["baked"].update(details);
            if(liveFull){
                const auto& pmx=externalDrivers_.at(instance).pmx;
                if(pmx.failed||!pmx.timing.rendered(out["frame"].get<int>())||
                   !pmx.updates||!pmx.timing.renders)
                    throw std::runtime_error("PMX pre-render pose unavailable");
                auto& b=out["baked"];
                b["space"]="rendererLocal";
                b["localToWorld"]=matrix;
                b["poseFrame"]=pmx.timing.frame;
                b["renderFrame"]=pmx.timing.renderFrame;
                b["poseUpdates"]=pmx.updates;
                b["active"]=scalar(get(GameObject(r.Get()),"get_activeInHierarchy"));
                b["enabled"]=scalar(get(r.Get(),"get_enabled"));
                b["forceRenderingOff"]=scalar(get(r.Get(),"get_forceRenderingOff"));
                b["isVisible"]=scalar(get(r.Get(),"get_isVisible"));
            }
            out["endFrame"]=frame();
            if(live){
                if(out["frame"]!=out["endFrame"])throw std::runtime_error("Render frame changed during BakeMesh");
                out["baked"]["phase"]="pre_render";
            }
        }catch(...){release();throw;}
        release();
        return out;
    }
    auto texture=[&](void* tex)->Json{
        if(!tex)return nullptr;
        auto j=tag(tex);
        for(auto k:{"get_width","get_height","get_mipmapCount","get_filterMode","get_wrapMode","get_isDataSRGB","get_isReadable"})
            j[k+4]=scalar(get(tex,k));
        return j;
    };
    if(shader)for(auto key:{"_MatCapMainLight","_MatCapParam","_MatCapLightColor","_MatCapRimLight",
            "_MatCapRimColor","_ShadeMultiplyColor","_ShadeAdditiveColor","_OutlineParam","_ActorShadowParams",
            "_ActorShadowParams2","_ActorShadowOffset0","_ActorShadowOffset1","_WorldToActorShadow","_ActorShadowmapTexture"}){
        const bool tex=!std::strcmp(key,"_ActorShadowmapTexture");
        auto fn=Method(shader,tex?"GetGlobalTexture":!std::strcmp(key,"_WorldToActorShadow")?"GetGlobalMatrix":"GetGlobalVector",1,true,{0x0e});
        Pin name(*this,NewManagedString(key));void* args[]{name.Get()};
        auto value=fn?Call(fn,nullptr,args):nullptr;
        out["globalReadback"][key]=tex?texture(value):scalar(value);
    }
    auto gc=Class("VL","VLActorShadowGroup");
    auto field=gc?FindField(gc,"_renderers"):nullptr;
    if(field&&fieldType_&&fieldFlags_&&!(fieldFlags_(field)&0x30)&&fieldValue_){
        Pin groups(*this,children(gc));
        for(uintptr_t i=0;groups.Get()&&i<arrayLength_(groups.Get())&&i<64;i++){
            auto group=entries(groups.Get())[i];if(!group)continue;
            auto j=tag(group);j["members"]=Json::array();
            auto items=fieldValue_(field,group);
            if(items){
                if(typeCode_(fieldType_(field))==0x1d){
                    for(uintptr_t k=0;k<arrayLength_(items)&&k<1024;++k)
                        j["members"].push_back(tag(entries(items)[k]));
                }else if(On(items,"get_Count")){
                    for(auto obj:Items(items))j["members"].push_back(tag(obj));
                }else j["unresolved"]=true;
            }
            out["shadowGroups"].push_back(j);
        }
    }
    auto blockClass=Class("UnityEngine","MaterialPropertyBlock");
    Pin block(*this,blockClass?objectNew_(blockClass):nullptr);
    if(block.Get())Call(On(block.Get(),".ctor"),block.Get());
    auto properties=[&](void* obj,bool mpb){
        Json j=Json::object();
        if(!obj)return Json(nullptr);
        if(mpb){
            j["empty"]=scalar(get(obj,"get_isEmpty"));
            if(j["empty"]==true)return j;
        }
        auto has=[&](const char* key,const char* typed){
            auto m=readName(obj,"HasProperty",key);
            if(!m&&mpb)m=readName(obj,typed,key);
            if(!m){j["presenceUnavailable"]=true;return false;}
            return scalar(m)==true;
        };
        for(auto key:{"_ShaderType","_ReceiveShadows","_Cull","_ZWrite","_ZTest","_StencilComp","_StencilPass",
                      "_AlphaClip","_Cutoff","_LayerWeight","_EnableLayerMap","_SpecularThreshold","_OutlineWidth"})
            if(has(key,"HasFloat"))j[key]=scalar(readName(obj,"GetFloat",key));
        for(auto key:{"_BaseColor","_Color","_ShadeColor","_BaseMap_ST","_MatCapMainLight","_MatCapParam","_ActorShadowParams","_OutlineParam"})
            if(has(key,"HasVector"))j[key]=scalar(readName(obj,"GetVector",key));
        for(auto key:{"_BaseMap","_DefMap","_ShadeMap","_LayerMap","_RampMap","_RampAddMap","_HighlightMap","_EmissionMap","_AnisotropicMap"})
            if(has(key,"HasTexture"))j[key]=texture(readName(obj,"GetTexture",key));
        return j;
    };
    Pin list(*this,children(Class("UnityEngine","Renderer")));
    const int count=list.Get()?int(arrayLength_(list.Get())):0;
    out["total"]=count;
    for(int i=offset;i<count&&i<offset+limit;++i){
        auto renderer=entries(list.Get())[i];if(!renderer)continue;
        Json row={{"index",i},{"renderer",tag(renderer)},{"type",ClassName(objectClass_(renderer))}};
        try{
            auto go=GameObject(renderer);
            row["object"]=tag(go);row["layer"]=Int(go,"get_layer");row["active"]=Bool(go,"get_activeInHierarchy");
            for(auto k:{"get_enabled","get_forceRenderingOff","get_isVisible","get_renderingLayerMask",
                        "get_shadowCastingMode","get_receiveShadows","get_lightProbeUsage","get_reflectionProbeUsage",
                        "get_localToWorldMatrix","get_sortingOrder"})
                row[k+4]=scalar(get(renderer,k));
            auto readBlock=[&](int index)->Json{
                if(!block.Get())return nullptr;
                auto fn=On(renderer,"GetPropertyBlock",index<0?1:2);
                if(!fn)return nullptr;
                void* args[]{block.Get(),&index};Call(fn,renderer,args);
                return properties(block.Get(),true);
            };
            row["block"]=readBlock(-1);
            void* meshObject=get(renderer,"get_sharedMesh");
            if(!meshObject){
                auto filter=Class("UnityEngine","MeshFilter");
                auto fn=Method(objectClass_(go),"GetComponent",1,false,{0x12});
                if(fn&&filter){
                    Pin type(*this,typeObject_(classType_(filter)));void* args[]{type.Get()};
                    meshObject=get(Call(fn,go,args),"get_sharedMesh");
                }
            }
            Pin mesh(*this,meshObject);
            if(mesh.Get()){
                auto m=mesh.Get();auto j=tag(m);
                for(auto k:{"get_vertexCount","get_subMeshCount","get_isReadable","get_blendShapeCount"})
                    j[k+4]=scalar(get(m,k));
                // Report the same source domain as bake_indices. Physical counts
                // are already available in shadowParts[].packedVertices.
                auto ids=landmarks(j.at("id").get<int>(),j.at("vertexCount").get<size_t>());
                if(ids)j["vertexCount"]=ids->indices.size();
                if(geometry&&j["isReadable"]==true&&j["vertexCount"].get<int>()<=250000){
                    for(auto k:{"get_vertices","get_normals","get_tangents","get_colors32","get_uv","get_uv2"}){
                        Pin a(*this,get(m,k));if(!a.Get())continue;
                        auto n=arrayLength_(a.Get());
                        const bool mapped=ids&&n==ids->vertexCount;
                        if(mapped)n=ids->indices.size();
                        auto source=[&](size_t v){return mapped?ids->lookup(v):v;};
                        j["streams"][k+4]=n;
                        if(n&&n<=250000&&(!std::strcmp(k,"get_normals")||!std::strcmp(k,"get_tangents"))){
                            const int stride=!std::strcmp(k,"get_normals")?3:4;
                            auto values=reinterpret_cast<float*>(entries(a.Get()));
                            int zero=0,invalid=0,nonUnit=0;
                            for(uintptr_t v=0;v<n;++v){
                                auto p=values+stride*source(v);
                                float l=p[0]*p[0]+p[1]*p[1]+p[2]*p[2];
                                if(!std::isfinite(l))invalid++;
                                else if(l<.0001f)zero++;
                                else if(std::abs(l-1.f)>.02f)nonUnit++;
                            }
                            j["directions"][k+4]={{"zero",zero},{"invalid",invalid},{"nonUnit",nonUnit}};
                        }
                        if(n&&n<=250000&&!std::strcmp(k,"get_colors32")){
                            std::array<int,16> width{},rim{},depth{},ramp{};
                            auto c=reinterpret_cast<unsigned char*>(entries(a.Get()));
                            for(uintptr_t v=0;v<n;++v){
                                auto p=c+4*source(v);
                                width[p[2]&15]++;depth[p[2]>>4]++;rim[p[3]>>4]++;ramp[p[1]&15]++;
                            }
                            j["histograms"]={{"width",width},{"depth",depth},{"rim",rim},{"ramp",ramp}};
                        }
                    }
                }
                row["mesh"]=j;
            }
            auto driver=externalDrivers_.find(instance);
            if(driver!=externalDrivers_.end())for(auto& pair:driver->second.shading)
                if(handleTarget_(pair.target)==renderer)row["donor"]=tag(handleTarget_(pair.source));
            Pin materials(*this,get(renderer,"get_sharedMaterials"));
            row["slots"]=Json::array();
            for(int k=0;materials.Get()&&k<int(arrayLength_(materials.Get()))&&k<64;++k){
                auto mat=entries(materials.Get())[k];
                Json slot={{"slot",k},{"material",tag(mat)},{"block",readBlock(k)}};
                if(mat){
                    slot["shader"]=tag(get(mat,"get_shader"));
                    slot["queue"]=scalar(get(mat,"get_renderQueue"));
                    slot["properties"]=properties(mat,false);
                    slot["headReflectionReadback"]=scalar(readName(mat,"GetMatrix","_HeadXAxisReflectionMatrix"));
                    for(auto name:{"_HeadDirection","_HeadUpDirection","_FadeParam","_MultiplyColor"})
                        slot["uniformReadback"][name]=scalar(readName(mat,"GetVector",name));
                    Pin words(*this,get(mat,"get_shaderKeywords"));
                    if(words.Get()){
                        slot["keywords"]=Json::array();
                        for(uintptr_t z=0;z<arrayLength_(words.Get())&&z<128;z++)
                            slot["keywords"].push_back(String(entries(words.Get())[z]));
                    }
                    auto pass=On(mat,"GetPassName",1);
                    if(pass&&On(mat,"get_passCount"))for(int z=0,n=std::min(64,Int(mat,"get_passCount"));z<n;z++){
                        void* args[]{&z};auto name=String(Call(pass,mat,args));
                        slot["passFlags"][name]=scalar(readName(mat,"GetShaderPassEnabled",name.c_str()));
                    }
                    // ShaderLab display names differ from the LightMode tags
                    // toggled on the cloned materials by NativeStaticFbx.
                    for(auto tag:Outline::shellPasses)
                        slot["passFlags"][tag]=scalar(readName(mat,"GetShaderPassEnabled",tag));
                }
                row["slots"].push_back(slot);
            }
        }catch(const std::exception& e){row["incomplete"]=e.what();}
        out["renderers"].push_back(row);
    }
    out["endFrame"]=frame();
    return out;
}
