    void SetExternalSelection(const std::string& id,int mask=0,const std::string& face={},const std::string& hair={},const std::array<std::string,4>& cards={}){if(pending_.active){pending_.accessoryCards=cards;pending_.externalId=id;pending_.faceCard=face;pending_.hairCard=hair;pending_.wearMask=mask;}}
    std::unordered_map<int,std::vector<void*>> externalAssets_;
    struct WearOwner {int scene;std::string unique;};
    std::map<int,WearOwner> wearing_;
    // Native renderers are borrowed, never added to the Destroy list.
    std::map<int,std::vector<void*>> hiddenOutfitBodies_;
    void RestoreOutfitBody(int instance){
        auto handles=hiddenOutfitBodies_.extract(instance);
        if(handles.empty())return;
        for(auto h:handles.mapped()){
            try{if(auto renderer=handleTarget_(h)){
                bool yes=true;void* args[]{&yes};
                Call(On(renderer,"set_enabled",1),renderer,args);
            }}catch(...){Trace("Outfit renderer no longer live");}
            freeHandle_(h);
        }
    }
    struct BorrowedScale {void* handle;std::array<float,3> value;};
    std::map<int,BorrowedScale> borrowedScale_;
    void ReleaseExternal(int instance){
        if(pmxProbe_.instance==instance)pmxProbe_={};
        if(auto scale=borrowedScale_.extract(instance);!scale.empty()){
            auto& v=scale.mapped();
            try{if(auto joint=handleTarget_(v.handle)){
                void* args[]{v.value.data()};
                Call(Method(objectClass_(joint),"set_localScale",1,false,{0x11}),joint,args);
            }}catch(...){Trace("Head scale restore unavailable");}
            freeHandle_(v.handle);
        }
        RestoreOutfitBody(instance);
        wearing_.erase(instance);
        ForgetRig(instance);
        auto it=externalAssets_.find(instance);if(it==externalAssets_.end())return;
        auto destroy=Method(Class("UnityEngine","Object"),"Destroy",1,true,{0x12});
        for(auto h:it->second){
            try{if(auto asset=handleTarget_(h)){void* args[]{asset};Call(destroy,nullptr,args);}}
            catch(...){Trace("External asset release failed");}
            freeHandle_(h);
        }
        externalAssets_.erase(it);
    }
    void PruneWearables(const std::vector<SceneActor>& actors){
        for(auto it=wearing_.begin();it!=wearing_.end();){
            const auto& [id,owner]=*it;
            auto found=std::find_if(actors.begin(),actors.end(),[&](const auto& actor){
                return actor.instance==id&&actor.scene==owner.scene&&
                       (!actor.identityValid||actor.uniqueId==owner.unique);
            });
            if(found==actors.end()){int stale=id;++it;ReleaseExternal(stale);}
            else ++it;
        }
    }
    void ClearWearables(){
        while(!wearing_.empty())ReleaseExternal(wearing_.begin()->first);
    }
    void WearOnActor(const SceneActor& expected,const std::string& id,int mask,const std::string& face={},const std::string& hair={},int size=1000,const std::array<std::string,4>& cards={}){
        if(faulted_){RejectMutation("wear");return;}
        if(!Ready()||Busy()){notice="人物操作尚未就绪";return;}
        auto actor=ResolveScenePoseActor(expected);
        if(!actor||!Bool(actor,"get_IsBuildSuccess")){notice="人物已变化，请重新扫描";return;}
        int instance=expected.instance;
        auto it=wearing_.find(instance);
        if(it!=wearing_.end()){
            if(expected.scene!=it->second.scene||expected.uniqueId!=it->second.unique){
                notice="人物身份已变化，请重新扫描";return;
            }
            if(mask){notice="请先还原当前人物，再应用新组合";return;}
            ReleaseExternal(instance);notice="已还原原生造型";return;
        }
        if(!mask){notice="当前人物没有外部搭配";return;}
        if(externalDrivers_.contains(instance)||externalAssets_.contains(instance)){
            notice="请选择原生人物试戴";return;
        }
        try{
            AttachRiggedFbx(actor,instance,id,mask,face,hair,cards);
            if(size!=1000&&!ApplyHeadSize(actor,size,instance))throw std::runtime_error("Head scale unavailable");
        }
        catch(const std::exception& e){
            ReleaseExternal(instance);
            notice=std::string("搭配应用失败：")+e.what();
        }
    }
    void AttachRiggedFbx(void* actor,int instance,const std::string& id,int wearMask=0,const std::string& faceCard={},const std::string& hairCard={},const std::array<std::string,4>& cards={}){
#ifdef GKMS_ACTORS_INTEGRATED
        if(externalBundle.empty()||externalAssets_.count(instance))throw std::runtime_error("External library unavailable");
        auto manifest=externalBundle.parent_path()/(id+".json");
        if(std::filesystem::file_size(manifest)>65536)throw std::runtime_error("Invalid model entry");
        std::ifstream file(manifest);auto entry=Json::parse(file);
        auto source=std::filesystem::u8path(entry.at("source").get<std::string>());
        bool pmx=!_wcsicmp(source.extension().c_str(),L".pmx");
        if(!source.is_absolute()||source.native().starts_with(L"\\\\")||(!pmx&&_wcsicmp(source.extension().c_str(),L".fbx")))throw std::runtime_error("Local FBX or PMX required");
        pmx_model::Stage stage;
        pmx_model::SourceTables pmxTables;
        pmx_model::DisplayRest pmxDisplay;
        pmx_model::OutlineData pmxOutlines;
        auto rig=pmx?pmx_model::read(source,nullptr,&pmxTables,&pmxDisplay,&pmxOutlines):ReadExternalRig(source);
        std::set<size_t> pmxMaskCandidates;
        if(pmx)for(size_t i=1;i<rig.parts.size();++i)
            if(pmx_model::bodyMaskCandidate(rig.parts[i-1],rig.parts[i]))pmxMaskCandidates.insert(i);
        const int baseMask=HeadParts::baseMask(wearMask,id,cards);
        if(!pmx&&(!wearMask||(baseMask&Wearables::Facewear)))
            Wearables::prepareFace(rig,source,!wearMask);
        // Detect the original preset before tuning. A cheek or outline edit
        // must not implicitly switch the face's definition-map baseline.
        const bool legacyFace=!pmx&&entry.value("liveFace",false)&&entry.value("anatomicalNormals",false)&&
            entry.value("faceResponse",-1)==128&&entry.value("faceOutline",-1)==24&&
            entry.value("cheekNormal",-1)==35&&entry.value("liveSurfaceGpu",false)&&entry.value("irisTrack",false);
        const auto fit=translatorFit_.read(externalBundle.parent_path().parent_path(),rig.profile);
        if(!fit.error.empty())Trace(("TranslatorFit.json ["+fit.status+"] "+fit.error).c_str());
        fit.merge(entry);
        const bool fitSourceOutline=entry.value("fitSourceOutline",true);
        const bool outfit=(wearMask&Outfit::Body)!=0;
        std::vector<int> wearableSlots;
        if(wearMask){
            if(pmx||(Wearables::available(rig)&(baseMask&15))!=(baseMask&15))throw std::runtime_error("Unavailable FBX accessories");
            if(outfit)wearableSlots=Outfit::sections(rig);
            else for(auto& part:rig.parts)wearableSlots.push_back(Wearables::classify(rig,part));
        }
        const bool swapFace=wearMask&HeadParts::Face,swapHair=wearMask&HeadParts::Hair;
        const bool driveFace=swapFace&&entry.value("liveFace",true);
        Outfit::configureAttachment(entry,wearMask);
        if(driveFace)entry["liveFace"]=true;
        const auto& tuning=fit.applied;
        const float neckStrength=tuning.value("neckDefStrength",1.f);
        const int skinGreen=tuning.value("skinDefGreen",pmx?127:128);
        auto& parts=rig.parts;
        const auto duplicateOral=!pmx&&entry.value("fitCavity",true)?DuplicateCavities(rig):std::set<size_t>{};
        auto require=[](auto p,const char* name){if(!p)throw std::runtime_error(name);return p;};
        auto klass=[&](const char* name){return require(Class("UnityEngine",name),name);};
        auto invoke=[&](void* obj,const char* name,int count=0,void** args=nullptr){
            require(obj,name);return Call(require(On(obj,name,count),name),obj,args);
        };
        auto track=[&](void* asset){
            auto& handles=externalAssets_[instance];
            handles.push_back(require(newHandle_(asset,false),"GC handle"));
        };
        auto array=[&](void* cls,const auto& values){
            auto a=require(arrayNew_(require(cls,"array type"),values.size()),"array allocation");
            std::memcpy(static_cast<char*>(a)+sizeof(void*)*4,values.data(),values.size()*sizeof(values[0]));
            return a;
        };
        auto component=[&](void* go,const char* name){
            Pin type(*this,require(typeObject_(classType_(klass(name))),name));
            void* args[]{type.Get()};
            return require(Call(Method(objectClass_(go),"AddComponent",1,false,{0x12}),go,args),name);
        };
        auto* parent=require(invoke(actor,"get_transform"),"Actor transform");
        Pin rt(*this,typeObject_(classType_(klass("Renderer"))));
        bool yes=true,no=false;void* renderArgs[]{rt.Get(),&yes};
        Pin originals(*this,require(Call(Method(objectClass_(actor),"GetComponentsInChildren",2,false,{0x12,2}),actor,renderArgs),"Original renderers"));
        auto n=arrayLength_(originals.Get());
        if(!n||n>2048)throw std::runtime_error("Invalid renderer count");
        auto old=reinterpret_cast<void**>(static_cast<char*>(originals.Get())+4*sizeof(void*));
        int layer=Int(require(invoke(old[0],"get_gameObject"),"Actor layer"),"get_layer");
        auto skinType=klass("SkinnedMeshRenderer");
        auto weightClass=klass("BoneWeight"),matrixClass=klass("Matrix4x4");
        uint32_t alignment{};
        if(valueSize_(weightClass,&alignment)!=sizeof(RigWeight)||valueSize_(matrixClass,&alignment)!=sizeof(RigMatrix))
            throw std::runtime_error("Unexpected Unity skin ABI");
        TargetRig target;
        NativeSkirtSkin nativeSkin;
        const bool nativeRequested=entry.value("nativeSkirt",true);
        auto arrayData=[](void* a){return static_cast<char*>(a)+4*sizeof(void*);};
        for(uintptr_t j=0;j<n;j++){
            if(!old[j]||!assignable_(skinType,objectClass_(old[j])))continue;
            auto nativeMesh=invoke(old[j],"get_sharedMesh");if(!nativeMesh)continue;
            Pin bind(*this,invoke(nativeMesh,"get_bindposes"));
            Pin bones(*this,invoke(old[j],"get_bones"));
            if(!bind.Get()||!bones.Get())continue;
            auto size=arrayLength_(bind.Get());if(size==0)continue;
            if(size>4096||size!=arrayLength_(bones.Get()))throw std::runtime_error("Invalid target bind array");
            auto transforms=reinterpret_cast<void**>(arrayData(bones.Get()));
            bool hasSkirt=false;
            for(uintptr_t k=0;k<size;k++){
                if(!transforms[k])continue;
                auto key=Text(transforms[k],"get_name");
                hasSkirt|=key.find("Skirt")!=std::string::npos;
                if(key.empty())continue;
                TargetBone b{};b.transform=transforms[k];
                std::memcpy(b.bind.data(),arrayData(bind.Get())+k*sizeof(RigMatrix),sizeof(RigMatrix));
                auto [it,added]=target.emplace(key,b);
                if(!added&&it->second.transform!=b.transform&&key=="Hips")throw std::runtime_error("Ambiguous skeleton root");
            }
            if(nativeRequested&&hasSkirt&&nativeSkin.source.empty()){
                auto count=Int(nativeMesh,"get_vertexCount");
                nativeSkin.find(externalBundle.parent_path().parent_path()/"NativeSkirt",count,int(size),target,pending_.requested.body);
            }
        }
        const bool pmxWhite=pmx&&std::any_of(parts.begin(),parts.end(),[](const auto& p){
            return p.pmxSurface==ExternalPart::PmxSurface::White;
        });
        const bool liveFace=entry.value("liveFace",pmx);
        // Keep facial motion separate from any optional shading preset.
        const bool sekaiMotion=rig.profile=="SEKAI"&&!swapFace&&entry.value("liveFace",true);
        const bool irisTrack=entry.value("irisTrack",pmx||sekaiMotion);
        const bool contour=entry.value("anatomicalNormals",false);
        const bool nativeLight=(contour||pmx)&&entry.value("nativeSkinLight",true);
        const bool hairSurface=entry.value("hairSurface",pmx);
        float reflectionGain=entry.value("reflectionGain",0.f);
        if(!(reflectionGain>=0&&reflectionGain<=4))throw std::runtime_error("Invalid hair reflection gain");
        const int gaze=entry.value("eyeFollow",pmx||(sekaiMotion&&irisTrack)?100:0);
        if(gaze<0||gaze>100)throw std::runtime_error("Invalid eyeFollow");
        // Eye bones belong to VLActorFaceModel, not the body renderers. Read both
        // arrays from the same owner and verify their managed types before use.
        std::array<TargetBone,2> eyeBones{};
        TargetBone faceBone{};
        std::vector<std::vector<float>> eyeWeights;
        std::string gazeStatus=gaze?"no face bind arrays":"off";
        if(gaze&&fieldValue_){
            auto fc=Class("VL.FaceSystem","VLActorFaceModel");
            auto bf=fc?FindField(fc,"bones"):nullptr;
            auto mf=fc?FindField(fc,"bindposes"):nullptr;
            if(bf&&mf&&typeCode_(fieldType_(bf))==0x1d&&typeCode_(fieldType_(mf))==0x1d){
                Pin type(*this,typeObject_(classType_(fc)));void* args[]{type.Get(),&yes};
                Pin found(*this,Call(Method(objectClass_(actor),"GetComponentsInChildren",2,false,{0x12,2}),actor,args));
                if(found.Get()&&arrayLength_(found.Get())==1){
                    auto face=*reinterpret_cast<void**>(arrayData(found.Get()));
                    Pin bones(*this,fieldValue_(bf,face)),bind(*this,fieldValue_(mf,face));
                    Pin bt(*this,arrayNew_(klass("Transform"),0)),mt(*this,arrayNew_(matrixClass,0));
                    if(bones.Get()&&bind.Get()&&bt.Get()&&mt.Get()&&
                       objectClass_(bones.Get())==objectClass_(bt.Get())&&objectClass_(bind.Get())==objectClass_(mt.Get())&&
                       arrayLength_(bones.Get())==arrayLength_(bind.Get())&&arrayLength_(bind.Get())<=256){
                        auto transforms=reinterpret_cast<void**>(arrayData(bones.Get()));
                        for(uintptr_t i=0;i<arrayLength_(bones.Get());++i)if(transforms[i]){
                            auto name=Text(transforms[i],"get_name");
                            if(name!="LeftEye"&&name!="RightEye"&&name!="Head_Face")continue;
                            auto& eye=name=="Head_Face"?faceBone:eyeBones[name=="LeftEye"?0:1];
                            eye.transform=transforms[i];
                            std::memcpy(eye.bind.data(),arrayData(bind.Get())+i*sizeof(RigMatrix),sizeof(RigMatrix));
                        }
                    }
                }
            }
            if(eyeBones[0].transform&&eyeBones[1].transform&&
               eyeBones[0].bind[12]>0&&eyeBones[1].bind[12]<0){
                for(auto& part:parts){
                    auto name=FaceKey(part.meshName);
                    auto& weights=eyeWeights.emplace_back();
                    if(pmx){
                        weights=part.pmxEyes;
                        for(auto& w:weights)w*=gaze*.01f;
                        continue;
                    }
                    const bool whole=name=="eyes"||name.starts_with("eyesclera_");
                    if(!whole&&name!="m_head"&&name!="m_face")continue;
                    for(auto& w:part.skin){
                        float amount=0;
                        for(int j=0;j<4;++j)if(w.weight[j]>0){
                            auto key=FaceKey(rig.bones.at(w.index[j]));
                            if(whole||key=="eye_l"||key=="eye_r")amount+=w.weight[j];
                        }
                        weights.push_back(amount*gaze*.01f);
                    }
                }
                gazeStatus="bound";
            }
        }
        if(liveFace&&!pmx)RestoreLashBand(rig);
        auto roles=liveFace&&!swapFace&&!pmx?EyeMasks(rig):std::vector<std::vector<int>>{};
        rig.fixedHair=entry.value("fixedHair",false);
        // Record the source weights before retargeting replaces them. Native
        // panels retain their original skin and full contact fit.
        std::optional<SkirtChains> skirtChains;
        if(!pmx&&rig.profile=="SCSP"&&entry.value("dynamicSkirt",true)&&entry.value("skirtProxy",true))
            skirtChains.emplace(rig);
        auto plan=pmx?stage.bind(rig,target,&nativeSkin,pmxTables,pmxDisplay):FitExternalRig(rig,target,&nativeSkin);
        if(skirtChains&&plan.nativeSkirt.empty())skirtChains->fitted(rig);
        NeckFit::Result seamFit;
        NeckFit::Ring opening;
        NeckFit::Result headFit;
        if(outfit||swapFace||swapHair){
            if(outfit)Outfit::retain(rig,plan,baseMask&31,wearableSlots);
            try{
                auto supported=outfit?Outfit::supportPanels(rig,plan,target):0;
                if(supported)Trace(("Outfit skirt fallback corners="+std::to_string(supported)).c_str());
                auto origin=NeckFit::pivot(target.at("Head").bind);
                Pin desc(*this,Call(On(actor,"get_descriptor"),actor));
                auto faceKey=desc.Get()?Text(desc.Get(),"get_face"):std::string{};
                if(faceKey.starts_with("mdl_chr_")&&faceKey.ends_with("_face")&&faceKey.size()<128&&
                   faceKey.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==faceKey.npos){
                    auto file=externalBundle.parent_path().parent_path()/"NeckFit"/(faceKey+".json");
                    opening=NeckFit::profile(NeckFit::read(file),origin);
                }
                // A newly downloaded face may not have a local profile yet.
                // Read the original face mesh only, never the skinned body.
                if(opening.empty()&&fieldValue_&&fieldType_){
                    auto fc=Class("VL.FaceSystem","VLActorFaceModel");
                    auto mf=fc?FindField(fc,"mesh"):nullptr;
                    if(mf&&fromType_(fieldType_(mf))==klass("Mesh")){
                        Pin type(*this,typeObject_(classType_(fc)));void* args[]{type.Get(),&yes};
                        Pin found(*this,Call(Method(objectClass_(actor),"GetComponentsInChildren",2,false,{0x12,2}),actor,args));
                        if(found.Get()&&arrayLength_(found.Get())==1){
                            Pin src(*this,fieldValue_(mf,*reinterpret_cast<void**>(arrayData(found.Get()))));
                            if(src.Get()&&Bool(src.Get(),"get_isReadable")&&Int(src.Get(),"get_vertexCount")<50000){
                                Pin pts(*this,invoke(src.Get(),"get_vertices")),ns(*this,invoke(src.Get(),"get_normals"));
                                Pin tri(*this,invoke(src.Get(),"get_triangles"));
                                Pin vecs(*this,arrayNew_(klass("Vector3"),0)),ints(*this,arrayNew_(Class("System","Int32"),0));
                                if(pts.Get()&&ns.Get()&&tri.Get()&&vecs.Get()&&ints.Get()&&
                                   objectClass_(pts.Get())==objectClass_(vecs.Get())&&objectClass_(ns.Get())==objectClass_(vecs.Get())&&
                                   objectClass_(tri.Get())==objectClass_(ints.Get())&&arrayLength_(pts.Get())==arrayLength_(ns.Get())&&
                                   arrayLength_(tri.Get())<=300000&&arrayLength_(pts.Get())<=50000){
                                    ExternalPart ref;
                                    auto p=reinterpret_cast<RigPoint*>(arrayData(pts.Get()));
                                    auto n0=reinterpret_cast<RigPoint*>(arrayData(ns.Get()));
                                    auto ix=reinterpret_cast<int*>(arrayData(tri.Get()));
                                    ref.vertices.assign(p,p+arrayLength_(pts.Get()));
                                    ref.normals.assign(n0,n0+arrayLength_(ns.Get()));
                                    ref.triangles.assign(ix,ix+arrayLength_(tri.Get()));
                                    opening=NeckFit::boundary(ref,origin,nullptr);
                                }
                            }
                        }
                    }
                }
                if(outfit&&!swapFace)seamFit=NeckFit::join(rig,plan,target,opening);
            }catch(const std::exception& e){Trace((std::string("Outfit neck unchanged: ")+e.what()).c_str());}
        }
        const bool planeGaze=irisTrack&&faceBone.transform&&!eyeWeights.empty()&&
            (rig.profile=="SCSP"||rig.profile=="MLTD");
        size_t irises=pmx&&irisTrack?pmx_model::irisShapes(rig):0;
        if(irisTrack&&gaze&&(rig.profile=="CGSS"||rig.profile=="UMA")){
            for(size_t i=0;i<eyeWeights.size();++i){
                auto mask=eyeWeights[i];
                for(float& v:mask)v*=100.f/gaze;
                irises+=AddIrisShapes(parts[i],mask);
            }
        }
        std::array<int,2> eyeCorners{};
        if(!eyeWeights.empty()){
            const int first=static_cast<int>(plan.bones.size());
            for(int j=0;j<2;++j){
                plan.bones.push_back(eyeBones[j]);
                plan.targets.push_back(j?"RightEye":"LeftEye");
            }
            for(size_t i=0;i<parts.size();++i)for(size_t j=0;j<eyeWeights[i].size();++j){
                float amount=std::clamp(eyeWeights[i][j],0.f,1.f);
                if(amount<.001f)continue;
                if(planeGaze){
                    ++eyeCorners[parts[i].vertices[j][0]>0];
                    continue;
                }
                auto& w=parts[i].skin[j];
                int side=parts[i].vertices[j][0]<0?0:1;
                int k=0;while(k<4&&w.weight[k]>0)++k;
                if(k==4){
                    k=0;
                    for(int h=1;h<4;++h)if(w.weight[h]<w.weight[k])k=h;
                }
                float remaining=1.f-w.weight[k];
                for(int h=0;h<4;++h)if(h!=k)w.weight[h]*=(1.f-amount)/remaining;

                w.index[k]=first+side;w.weight[k]=amount;
                ++eyeCorners[side];
            }
        }
        if(swapFace||swapHair){
            if(!outfit)HeadParts::retainBase(rig,plan,baseMask,wearableSlots);
            headFit=HeadParts::append(rig,plan,target,manifest.parent_path(),faceCard,hairCard,
                                      wearMask,opening,outfit&&swapFace?&seamFit:nullptr);
        }
        bool sourceVowels=false;
        size_t faceChanges=liveFace?RefineLiveFace(rig,&sourceVowels):0;
        const size_t sekaiLipFix=sekaiMotion?SekaiFace::repairLipWinding(rig):0;
        if(sekaiMotion)faceChanges=SekaiFace::adapt(rig);
        const bool sekaiActive=sekaiMotion&&faceChanges!=0;
        SekaiFace::SurfaceFit sekaiFit;
        if(sekaiActive)sekaiFit.fit(rig);
        sourceVowels|=sekaiActive;
        // Direct SEKAI cards have a functioning facial rig without the
        // legacy Live preset. Do not turn on unrelated hair/hand fitting.
        const bool sekaiLighting=sekaiActive&&entry.value("anatomicalNormals",true)&&
            entry.value("nativeSkinLight",true)&&entry.value("nativeFaceField",true);
        const bool liveLighting=liveFace||sekaiLighting;
        const bool nativeHeadLight=nativeLight||sekaiLighting;
        for(size_t i=0;i<roles.size();++i)SplitEyeIslands(rig,i,roles[i]);
        auto layers=!wearMask&&(entry.value("sourceEyeReflection",false)||rig.profile=="UMA")?AddEyeReflections(rig):0;
        if(liveFace||sekaiActive||layers||irises){
            plan.vertices=plan.morphs=0;
            for(auto& p:parts){plan.morphs+=p.morphs.size();plan.vertices+=p.vertices.size();}
        }
        // Opt in per converted model only. Do not change unprofiled body materials.
        const int neckResponse=entry.value("neckResponse",-1);
        if(neckResponse < -1 || neckResponse > 127)throw std::runtime_error("Invalid neckResponse");
        if(neckResponse>=0)SplitNeckSurface(rig,plan);
        float chin=nativeHeadLight?ChinLevel(rig):0;
        if(wearMask&&!outfit&&!swapFace&&!swapHair)HeadParts::retainBase(rig,plan,baseMask,wearableSlots);
        if(wearMask)HeadParts::appendAccessories(rig,plan,target,manifest.parent_path(),id,wearMask,cards);
        auto& driver=externalDrivers_[instance];

        driver.report={{"externalId",id},{"profile",rig.profile},{"axisX",rig.x},{"axisZ",rig.z},
            {"invertedNormals",plan.invertedNormals},{"targets",plan.targets},{"fallbackClusters",plan.fallback},{"dynamicClusters",plan.dynamic},
            {"vertices",plan.vertices},{"morphs",plan.morphs},{"parts",parts.size()}};
        if(outfit){
            driver.report["neckFit"]=seamFit.report();
            Trace(("Outfit neck "+id+" "+seamFit.report().dump()).c_str());
        }
        if(swapFace||swapHair){
            driver.report["faceCard"]=faceCard;driver.report["hairCard"]=hairCard;
            driver.report["headFit"]=headFit.report();
        }
        driver.report["liveFace"]=liveFace||sekaiActive;
        if(sekaiMotion){
            driver.report["sekaiLipWinding"]=sekaiLipFix+sekaiFit.lipFaces;
            driver.report["sekaiLipNormals"]=sekaiFit.lipNormals;
            driver.report["sekaiScleraFans"]=sekaiFit.whites;
        }
        driver.report["translatorFit"]=fit.report();
        driver.report["fitSourceOutline"]=fitSourceOutline;
        if(pmx)driver.report["parentInfluences"]=rig.parentInfluences;
        driver.report["nativeSkirt"]={{"body",pending_.requested.body},{"source",plan.nativeSkirt},{"layers",plan.nativeLayers},
            {"transitionCorners",plan.nativeTransitions}};
        driver.report["refinedChannels"]=faceChanges;
        driver.report["gaze"]={{"status",gazeStatus},{"percent",gaze},{"corners",eyeCorners}};
        driver.report["gaze"]["irisShapes"]=irises;
        driver.report["gaze"]["reflectionLayers"]=layers;
        driver.report["fixedHair"]=rig.fixedHair;
        driver.report["neckResponse"]=neckResponse;driver.report["weightedTargets"]=plan.weightedTargets;
        driver.report["secondary"]=plan.secondary;
        auto pin=[&](void* p){auto h=require(newHandle_(p,false),"External handle");driver.pins.push_back(h);return h;};
        auto goType=klass("GameObject");
        auto makeChild=[&](void* owner,const char* name){
            Pin go(*this,require(objectNew_(goType),"GameObject"));
            Pin label(*this,NewManagedString(name));void* init[]{label.Get()};
            Call(require(Method(goType,".ctor",1,false,{0x0e}),"GameObject(string)"),go.Get(),init);
            try{
                auto transform=require(invoke(go.Get(),"get_transform"),"Transform");
                void* attach[]{owner,&no};invoke(transform,"SetParent",2,attach);
                void* value[]{&layer};invoke(go.Get(),"set_layer",1,value);
            }catch(...){
                void* args[]{go.Get()};Call(Method(klass("Object"),"Destroy",1,true,{0x12}),nullptr,args);throw;
            }
            return go.Get();
        };
        Pin root(*this,makeChild(parent,"GakuActors_External"));
        if(wearMask)track(root.Get());
        void* off[]{&no};invoke(root.Get(),"SetActive",1,off);
        auto rootTransform=invoke(root.Get(),"get_transform");
        // Sample the carrier before any fit substitutes a private transform.
        // Ignore secondary motion itself when deciding whether a pose changed.
        auto& hold=driver.hold;
        if(!wearMask&&target.count("Hips")){
            hold.world=On(rootTransform,"get_localToWorldMatrix");
            hold.rotation=On(rootTransform,"get_rotation");
            hold.write=Method(objectClass_(rootTransform),"SetPositionAndRotation",2,false,{0x11,0x11});
            hold.scale=On(rootTransform,"get_lossyScale");
            hold.resize=On(rootTransform,"set_localScale",1);
            hold.bind=Method(skinType,"set_bones",1,false);
            if(hold.world&&hold.rotation&&hold.write&&hold.scale&&hold.resize&&hold.bind){
                hold.controls.push_back(pin(rootTransform));
                for(const auto& [name,bone]:target){
                    if(!bone.transform||name.ends_with("_S")||name.ends_with("_H"))continue;
                    if(name=="Hips"||name.starts_with("Spine")||name=="Head"||name=="Neck"||
                       name.ends_with("Shoulder")||name.ends_with("Arm")||name.ends_with("Hand")||
                       name.ends_with("Leg")||name.ends_with("Foot")||name.ends_with("ToeBase"))
                        hold.controls.push_back(pin(bone.transform));
                }
            }
        }
        // Only the imported skin sees these transforms. The animator, grip,
        // camera and physics continue to own the original carrier bones.
        if(pmx){
            using C=ExternalCloth;
            auto& p=driver.pmx;
            driver.report["pmxBdef"]=p.skin.prepare(pmxTables,rig,plan,stage,pmxDisplay.unit);
            p.stage=std::move(stage);
            auto n=p.stage.pivots.size();
            if(!rootTransform||p.stage.native.empty()||p.stage.native.size()>n||
               plan.bones.size()!=n+(eyeWeights.empty()?0:2)||plan.targets.size()!=plan.bones.size())
                throw std::runtime_error("PMX stage layout mismatch");
            p.root=pin(parent);
            p.display=pin(rootTransform);
            p.world=On(rootTransform,"get_localToWorldMatrix");
            p.inverse=On(rootTransform,"get_worldToLocalMatrix");
            if(!p.world||!p.inverse||fromType_(result_(p.world))!=matrixClass||
               fromType_(result_(p.inverse))!=matrixClass)
                throw std::runtime_error("Missing PMX stage matrix access");
            p.setPose=Method(objectClass_(rootTransform),"SetLocalPositionAndRotation",2,false,{0x11,0x11});
            if(!p.setPose){
                p.setPosition=On(rootTransform,"set_localPosition",1);
                p.setRotation=On(rootTransform,"set_localRotation",1);
                if(!p.setPosition||!p.setRotation)throw std::runtime_error("Missing PMX proxy setters");
            }
            for(auto& bone:p.stage.native){
                p.carriers.push_back(pin(require(bone.transform,"PMX stage carrier")));
                bone.transform=nullptr; // retain only the managed handle
            }
            p.carrier.resize(p.carriers.size());
            auto head=std::find(plan.targets.begin(),plan.targets.end(),"Head");
            p.head=size_t(head-plan.targets.begin());
            if(p.head>=p.carriers.size())throw std::runtime_error("Missing PMX head driver");
            std::map<size_t,std::pair<float,RigPoint>> tips;
            for(auto& part:rig.parts)for(size_t j=0;j<part.skin.size();++j){
                auto& w=part.skin[j];
                for(int k=0;k<4;++k)if(w.weight[k]>0){
                    size_t i=w.index[k];
                    if(i>=p.carriers.size()||!p.stage.secondary.at(i)||
                       plan.targets.at(i).find("Hair")==std::string::npos)continue;
                    auto v=part.vertices.at(j);
                    auto lever=C::sub(v,p.stage.pivots.at(i));
                    auto& tip=tips[i];
                    float score=C::dot(lever,lever)*w.weight[k]*w.weight[k];
                    if(score>=tip.first)tip={score,v};
                }
            }
            for(auto& [i,tip]:tips)p.hair.push_back({i,tip.second});
            auto pivot=[](const RigMatrix& bind){
                return C::inverseVector(bind,C::mul(C::col(bind,12),-1));
            };
            for(size_t i=n;i<plan.bones.size();++i){
                auto& b=plan.bones[i];
                if(plan.targets[i]!=(i==n?"LeftEye":"RightEye"))throw std::runtime_error("Invalid PMX gaze layout");
                auto original=pivot(b.bind);
                auto center=C::add(p.stage.pivots[p.head],C::sub(original,pivot(p.stage.native[p.head].bind)));
                p.eyes.push_back({pin(require(b.transform,"PMX gaze driver")),b.bind,original,center});
                b.bind={1,0,0,0,0,1,0,0,0,0,1,0,-center[0],-center[1],-center[2],1};
            }
            for(size_t i=0;i<plan.bones.size();++i){
                Pin child(*this,makeChild(rootTransform,("PMX_"+std::to_string(i)).c_str()));
                auto transform=require(invoke(child.Get(),"get_transform"),"PMX skin proxy");
                p.proxies.push_back(pin(transform));
                plan.bones[i].transform=transform;
            }
            p.last.resize(p.proxies.size());
            p.next.resize(p.proxies.size());
            TickPmxStage(p,-1);
            if(p.failed)throw std::runtime_error(p.error);
        }
        auto& pose=driver.sourcePose;
        if(!wearMask&&pose.pivots.prepare(rig,target)){
            pose.world=On(parent,"get_localToWorldMatrix");
            pose.rotation=On(parent,"get_rotation");
            pose.write=Method(objectClass_(parent),"SetPositionAndRotation",2,false,{0x11,0x11});
            if(pose.world&&pose.rotation&&pose.write&&fromType_(result_(pose.world))==matrixClass){
                using P=Scsp::Pivots;
                pose.root=pin(rootTransform);
                // SCSP proxies receive world positions and rotations. Give
                // only those proxies the carrier's missing uniform scale.
                Pin group(*this,makeChild(rootTransform,"SCSP_Proxies"));
                auto groupTransform=require(invoke(group.Get(),"get_transform"),"SCSP proxy group");
                pose.display=pin(groupTransform);
                for(int j=0;j<P::N;++j)pose.joints[j]=pin(target.at(P::names[j]).transform);
                std::vector<int> linkIds(plan.targets.size(),-1);
                for(size_t i=0;i<plan.targets.size();++i){
                    auto& key=plan.targets[i];
                    int joint=P::owner(key);
                    if(joint==P::Chest)continue;
                    auto& bone=plan.bones.at(i);
                    Pin child(*this,makeChild(groupTransform,("SCSP_"+key).c_str()));
                    auto proxy=require(invoke(child.Get(),"get_transform"),"SCSP skin proxy");
                    linkIds[i]=int(pose.links.size());
                    pose.links.push_back({pin(bone.transform),pin(proxy),joint,key!=P::names[joint]});
                    pose.links.back().armSegment=NativeArmFit::segment(key);
                    if((joint==P::LA||joint==P::RA)&&key==P::names[joint]){
                        auto helper=target.find(key+"_H");
                        if(helper!=target.end()&&helper->second.transform&&P::sameAxes(bone.bind,helper->second.bind))
                            pose.links.back().swing=pin(helper->second.transform);
                    }
                    bone.transform=proxy;
                    if(joint==P::Head&&key=="Head")target.at("Head").transform=proxy;
                }
                if(entry.value("scspHandContact",true))pose.contact.prepare(rig,plan,linkIds);
                // Only the imported mesh and its collision sampler use these
                // private links. Leave the animator and the carrier untouched.
                pose.jacket.prepare(plan,target);
                if(!pose.jacket.chains.empty())pose.jacket.hip=pin(target.at("Hips").transform);
                for(auto& c:pose.jacket.chains){
                    c.native=pin(target.at(c.root).transform);
                    for(auto& l:c.links){
                        auto& bone=plan.bones.at(l.index);
                        Pin child(*this,makeChild(groupTransform,("SCSP_"+plan.targets.at(l.index)).c_str()));
                        l.native=pin(bone.transform);
                        bone.transform=require(invoke(child.Get(),"get_transform"),"Jacket proxy");
                        l.proxy=pin(bone.transform);
                    }
                }
                TickSourcePose(pose);
                if(pose.failed)throw std::runtime_error("SCSP skin initialization");
            }
        }
        auto& grip=driver.grip;
        grip.owner=pin(parent);
        grip.childOf=On(parent,"IsChildOf",1);
        grip.type=Class("ActorAnimation","ActorAnimationConstraintTransformBone");
        grip.write=Method(skinType,"SetBlendShapeWeight",2,false,{8,0x0c});
        grip.read=Method(skinType,"GetBlendShapeWeight",1,false,{8});
        grip.alive=Method(klass("Object"),"op_Implicit",1,true,{0x12});
        grip.world=On(parent,"get_localToWorldMatrix");
        grip.inverse=On(parent,"get_worldToLocalMatrix");
        if(grip.type)for(int slot=0;slot<4;++slot){
            grip.bones[slot]=FindField(grip.type,("constraintSource"+std::to_string(slot)).c_str());
            grip.weights[slot]=FindField(grip.type,("constraintWeight"+std::to_string(slot)).c_str());
        }
        // PMX records the final proxy palette, including the optional floor
        // prop added below. Keep other profiles at their original capture point.
        auto captureRig=[&](){
#include "NativeRigCaptureSetup.inl"
        };
        if(!pmx)captureRig();
        auto& strands=driver.strands;
        // A converted face may be active without a shading preset. Keep the
        // same collision path for either source of live facial motion.
        if((liveFace||sekaiActive||swapHair)&&entry.value("strandContact",true)){
            strands.prepare(rig,plan);
            // Only seed the FBX contact correction. PMX drives its own history.
            strands.continuous=!pmx;
            if(!strands.used.empty()){
                strands.read=require(On(plan.bones.at(*strands.used.begin()).transform,"get_localToWorldMatrix"),"Hair pose");
                for(int k:strands.used){
                    strands.handles.at(k)=pin(plan.bones.at(k).transform);
                    strands.bind.at(k)=plan.bones.at(k).bind;
                }
            }
        }
        auto& cloth=driver.cloth;
        auto& tensile=driver.tensile;
        const bool nativeContact=!plan.nativeSkirt.empty()&&entry.value("fitPanelStrain",true);
        const bool wrap=nativeContact&&!pmx&&cloth.prepareNativeWrap(rig,plan);
        if(nativeContact&&!wrap){
            tensile.prepare(rig,plan);
            if(!tensile.used.empty()){
                tensile.read=require(On(plan.bones.at(*tensile.used.begin()).transform,"get_localToWorldMatrix"),"Panel pose");
                for(int k:tensile.used){
                    tensile.handles.at(k)=pin(plan.bones.at(k).transform);
                    tensile.bind.at(k)=plan.bones.at(k).bind;
                }
            }
        }
        if(wrap||(plan.nativeSkirt.empty()&&entry.value("dynamicSkirt",true))){
            if(!wrap)cloth.prepare(rig,plan);
            cloth.continuous=true;
            if(!cloth.used.empty()){
                if(!wrap&&skirtChains)cloth.proxy.prepare(*skirtChains,cloth.cloth,cloth.faces);
                cloth.read=On(plan.bones.at(cloth.hip).transform,"get_localToWorldMatrix");
                cloth.bind.resize(plan.bones.size());
                for(int k:cloth.used){
                    cloth.handles[k]=pin(plan.bones.at(k).transform);
                    cloth.bind[k]=plan.bones.at(k).bind;
                }
            }
        }
        ScspTeeth::Fit teeth;
        driver.liveFace=liveFace||sekaiActive;
        if(driver.liveFace){
            float span=entry.value("lipTransitionMs",0.f);
            if(!(span>=0&&span<=200))throw std::runtime_error("Invalid lip transition");
            bool probe=entry.value("lipProbe",false);
            LipTransition::Markers lipAnchors;
            if(driver.lip.fit(rig,false,&lipAnchors)){
                if(sourceVowels&&rig.profile=="SCSP"&&entry.value("fitTeeth",true))
                    teeth.prepare(rig,lipAnchors);
                driver.report["sourceVowels"]=sourceVowels;
                if(!sourceVowels&&entry.value("fitOpening",true))driver.lip.fitOpening(tuning.value("lipLimitScale",1.f));
                driver.report["mouthFit"]={{"widthMm",driver.lip.headWidthMm},{"gapMm",driver.lip.gap[24]},
                    {"openingEnvelope",driver.lip.envelope},{"scale",driver.lip.openingScale}};
                driver.lip.spanMs=span;
                for(size_t i=1;i<driver.lip.limits.size();++i){
                    float cap=driver.lip.limits[i];
                    if(cap>0&&cap<1)driver.report["mouthFit"]["limits"][NumberedRole("mouth",int(i))]=cap;
                }
                driver.probeLips=probe;
            }
        }
        driver.sekai.active=sekaiActive;
        driver.sekai.tracking=sekaiActive&&irisTrack&&gaze&&faceBone.transform&&
            !eyeWeights.empty()&&driver.sekai.fit(rig);
        if(planeGaze||driver.sekai.tracking){
            driver.head=pin(faceBone.transform);
            driver.faceBind=faceBone.bind;
            for(int i=0;i<2;++i)driver.eyeBind[i]=eyeBones[i].bind;
            driver.eyeGain=gaze*.01f;
        }
        if(!eyeWeights.empty())for(int i=0;i<2;++i)driver.eyes[i]=pin(eyeBones[i].transform);
        std::vector<RigMatrix> matrices;
        // A floor prop follows the actor root, never the animated hip.
        const bool hasStand=std::any_of(parts.begin(),parts.end(),[](const auto& p){
            return p.attachment==ExternalPart::Attachment::Stand;
        });
        const int standIndex=int(plan.bones.size());
        if(hasStand){
            auto base=plan.bones.front();
            base.transform=parent;
            base.bind={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            plan.bones.push_back(base);
            plan.targets.push_back("ExternalStand");
            for(auto& part:parts)if(part.attachment==ExternalPart::Attachment::Stand)
                for(auto& w:part.skin){w={};w.index[0]=standIndex;w.weight[0]=1;}
        }
        if(pmx)captureRig();
        if(pmx)driver.pmx.count=plan.bones.size();
        // A direct Swing reference would still animate while the private
        // SCSP/PMX proxies are held. Give only these references a pause copy.
        std::map<size_t,void*> holdBones;
        if(!hold.controls.empty()&&!pmx)for(size_t i=0;i<plan.bones.size();++i){
            const auto& key=plan.targets.at(i);
            if(!key.ends_with("_S"))continue;
            auto original=target.find(key);
            auto live=plan.bones[i].transform;
            if(original==target.end()||original->second.transform!=live)continue;
            Pin child(*this,makeChild(rootTransform,("Held_"+key).c_str()));
            auto copy=require(invoke(child.Get(),"get_transform"),"Pause proxy");
            holdBones.emplace(i,copy);
            hold.bones.push_back({pin(live),pin(copy)});
        }
        Pin boneArray(*this,require(arrayNew_(klass("Transform"),plan.bones.size()),"bone allocation"));
        auto setter=require(Method(objectClass_(boneArray.Get()),"SetValue",2,false,{0x1c,8}),"Array.SetValue");
        for(int j=0;j<int(plan.bones.size());j++){
            void* a[]{plan.bones[j].transform,&j};Call(setter,boneArray.Get(),a);
            if(reinterpret_cast<void**>(arrayData(boneArray.Get()))[j]!=plan.bones[j].transform)
                throw std::runtime_error("Transform binding mismatch");
            matrices.push_back(plan.bones[j].bind);
        }
        Pin binds(*this,array(matrixClass,matrices));
        std::map<std::string,int> channels;
        try{
            if(auto faceClass=Class("VL.FaceSystem","VLActorFaceModel");faceClass&&plan.morphs){
                Pin type(*this,typeObject_(classType_(faceClass)));void* args[]{type.Get(),&yes};
                Pin found(*this,Call(Method(objectClass_(actor),"GetComponentsInChildren",2,false,{0x12,2}),actor,args));
                if(found.Get()&&arrayLength_(found.Get())==1){
                    auto face=require(*reinterpret_cast<void**>(arrayData(found.Get())),"FaceModel");
                    driver.face=pin(face);driver.read=Method(faceClass,"GetBlendShapeWeight",1,false,{8});
                    driver.write=Method(skinType,"SetBlendShapeWeight",2,false,{8,0x0c});
                    auto length=Int(face,"get_blendShapeLength");
                    if(driver.read&&driver.write&&typeCode_(result_(driver.read))==0x0c&&length>0&&length<=4096){
                        for(int j=0;j<length;j++){
                            void* a[]{&j};auto key=FaceRole(String(invoke(face,"GetBlendShapeName",1,a)));
                            channels.emplace(key,j);
                        }
                    }
                }
            }
        }catch(...){driver.failed=true;channels.clear();}
        driver.report["sourceChannels"]=channels.size();
        if((pmx&&liveFace)||sekaiActive){
            driver.speech.bind(rig,channels);
            driver.report["speechTracks"]=driver.speech.tracks.size();
            driver.report["speechGaps"]=driver.speech.measured;
        }
        if(irisTrack)for(auto key:{"iris_001","iris_002","under045","side090","side045l","side045r"})
            if(channels.count(key))driver.probes.emplace(key,channels.at(key));
        auto materialType=klass("Material");
        const int lightIndex=Int(actor,"get_index");
        if(lightIndex>=ActorLighting::Slots){
            driver.setLightIndex=Method(materialType,"SetFloat",2,false,{0x0e,0x0c});
            if(driver.setLightIndex){
                driver.lightSlot=lightIndex;
                driver.lightKey=pin(NewManagedString("_ActorIndex"));
            }
        }
        const void* materialCtor=nullptr;void* it=nullptr;
        while(auto m=methods_(materialType,&it)){
            if(!std::strcmp(methodName_(m),".ctor")&&methodCount_(m)==1&&fromType_(param_(m,0))==materialType){materialCtor=m;break;}
        }
        require(materialCtor,"Material(Material)");
        std::map<std::string,void*> templates, donors;
        auto property=[&](void* material,const char* key){
            Pin name(*this,NewManagedString(key));void* args[]{name.Get()};
            auto p=Call(Method(materialType,"HasProperty",1,false,{0x0e}),material,args);
            return p&&*static_cast<bool*>(unbox_(p));
        };
        std::vector<void*> outfitBodies;
        bool foundFace=false,foundHair=false,foundBody=false;size_t headCount=0;
        for(uintptr_t j=0;j<n;j++)if(old[j]){
            bool bodyMat=false,headMat=false,faceMat=false,hairMat=false;
            Pin mats(*this,invoke(old[j],"get_sharedMaterials"));
            if(!mats.Get()||arrayLength_(mats.Get())>128)continue;
            auto items=reinterpret_cast<void**>(arrayData(mats.Get()));
            for(uintptr_t k=0;k<arrayLength_(mats.Get());k++)if(items[k]&&property(items[k],"_BaseMap")){
                auto name=Text(items[k],"get_name");
                auto suffix=name.find(" (");if(suffix!=std::string::npos)name.resize(suffix);
                templates.emplace(name,items[k]); donors.emplace(name,old[j]);
                bodyMat|=name=="m_bdy"||name=="m_bdyco"||name.starts_with("m_bdy_");
                faceMat|=name.starts_with("m_fce")||name=="m_eye"||name=="m_fcp";
                hairMat|=name.starts_with("m_hir");
                headMat|=name.starts_with("m_hir")||name.starts_with("m_fce")||name=="m_eye";
            }
            if((swapFace||swapHair)&&Bool(old[j],"get_enabled")&&HeadParts::hide(wearMask,faceMat,hairMat,bodyMat)){
                foundFace|=faceMat;foundHair|=hairMat;++headCount;
                outfitBodies.push_back(old[j]);
            }
            if(outfit&&assignable_(skinType,objectClass_(old[j]))&&Bool(old[j],"get_enabled")){
                auto mesh=invoke(old[j],"get_sharedMesh");
                if(mesh&&Outfit::nativeBody(Text(mesh,"get_name"),bodyMat,headMat))
                    {outfitBodies.push_back(old[j]);foundBody=true;}
            }
        }
        if((swapFace&&!foundFace)||(swapHair&&!foundHair))throw std::runtime_error("No separate native head renderer");
        if(outfit&&!foundBody)throw std::runtime_error("No separate native body renderer");
        std::string keys;for(auto& pair:templates)keys+=pair.first+" ";
        driver.report["materials"]=keys;
        FaceLightReference referenceLight;
        SkinLight::Jaw jawLight;
        Scsp::ScleraField sclera;
        if(liveLighting&&templates.count("m_fce")&&entry.value("nativeFaceField",true)&&fieldValue_&&fieldType_){
            try{
                auto fc=Class("VL.FaceSystem","VLActorFaceModel");
                auto mf=fc?FindField(fc,"mesh"):nullptr;
                if(mf&&fromType_(fieldType_(mf))==klass("Mesh")){
                    Pin type(*this,typeObject_(classType_(fc)));void* args[]{type.Get(),&yes};
                    Pin found(*this,Call(Method(objectClass_(actor),"GetComponentsInChildren",2,false,{0x12,2}),actor,args));
                    if(found.Get()&&arrayLength_(found.Get())==1){
                        auto face=*reinterpret_cast<void**>(arrayData(found.Get()));
                        Pin src(*this,fieldValue_(mf,face));
                        if(src.Get()&&Bool(src.Get(),"get_isReadable")&&Int(src.Get(),"get_subMeshCount")==9){
                            Pin pts(*this,invoke(src.Get(),"get_vertices")),ns(*this,invoke(src.Get(),"get_normals"));
                            Pin check(*this,arrayNew_(klass("Vector3"),0));
                            auto count=pts.Get()?arrayLength_(pts.Get()):0;
                            if(count&&count<50000&&ns.Get()&&arrayLength_(ns.Get())==count&&check.Get()&&
                               objectClass_(pts.Get())==objectClass_(check.Get())&&objectClass_(ns.Get())==objectClass_(check.Get())){
                                std::set<int> skin,eyeWhite;
                                auto get=Method(objectClass_(src.Get()),"GetTriangles",1,false,{8});
                                Pin integers(*this,arrayNew_(Class("System","Int32"),0));
                                Pin slots(*this,invoke(donors.at("m_fce"),"get_sharedMaterials"));
                                if(get&&integers.Get()&&slots.Get()&&arrayLength_(slots.Get())==9)for(int slot:{2,8,4}){
                                    if(slot==4&&(rig.profile!="SCSP"||!nativeLight))continue;
                                    auto mat=reinterpret_cast<void**>(arrayData(slots.Get()))[slot];
                                    if(!mat||!Text(mat,"get_name").starts_with(slot==4?"m_ebs":"m_fce"))continue;
                                    void* arg[]{&slot};Pin tri(*this,Call(get,src.Get(),arg));
                                    if(!tri.Get()||objectClass_(tri.Get())!=objectClass_(integers.Get())||arrayLength_(tri.Get())>300000)continue;
                                    auto first=reinterpret_cast<int*>(arrayData(tri.Get()));
                                    auto& destination=slot==4?eyeWhite:skin;
                                    destination.insert(first,first+arrayLength_(tri.Get()));
                                }
                                auto p=reinterpret_cast<RigPoint*>(arrayData(pts.Get()));
                                auto normals=reinterpret_cast<RigPoint*>(arrayData(ns.Get()));
                                std::vector<RigPoint> points(p,p+count),directions(normals,normals+count);
                                if(referenceLight.prepare(points,directions,skin)&&nativeHeadLight)
                                    jawLight.prepare(points,directions,skin);
                                if(!eyeWhite.empty())sclera.prepare(points,directions,eyeWhite);
                            }
                        }
                    }
                }
            }catch(...){referenceLight.samples.clear();jawLight.samples.clear();driver.report["faceFieldUnavailable"]=true;}
        }
        driver.report["faceFieldSamples"]=referenceLight.samples.size();
        driver.report["jawLightSamples"]=jawLight.samples.size();
        if(!templates.count("m_bdy"))throw std::runtime_error("No native body material: "+keys);
        auto apply=[&](void* material,const char* key,void* value,bool number=false){
            if(!property(material,key))return;
            Pin name(*this,NewManagedString(key));void* args[]{name.Get(),value};
            Call(Method(materialType,number?"SetFloat":"SetTexture",2,false,{0x0e,number?0x0c:0x12}),material,args);
        };
        auto load=require(Method(klass("ImageConversion"),"LoadImage",3,true,{0x12,0x1d,2}),"ImageConversion.LoadImage");
        auto textureName=[](const std::filesystem::path& path){
            auto u=path.filename().u8string();
            return std::string(u.begin(),u.end());
        };
        std::map<std::filesystem::path,void*> textures;
        std::map<std::filesystem::path,void*> hairTextures;
        // A body atlas can also be referenced by a separate skin or face pass.
        std::map<std::filesystem::path,void*> fabricTextures;
        std::map<std::filesystem::path,void*> clippedTextures;
        // A shared atlas must not be changed for its other material slots.
        std::map<std::filesystem::path,void*> eyeHighlightTextures;
        std::set<std::filesystem::path> coverageMasks;
        std::set<std::string> dressBlend;
        if(!pmx&&rig.profile=="SCSP"&&entry.contains("scspDressBlend")&&entry["scspDressBlend"].is_array())
            for(const auto& key:entry["scspDressBlend"])if(key.is_string())dressBlend.insert(key.get<std::string>());
        auto dressKey=[&](const ExternalPart& part){
            return Wearables::lower(part.meshName+"/"+textureName(part.texture.stem()));
        };
        // Coverage is independent of the optional character outline fit.
        Outline::Cache inkCache;
        if(!pmx){
            inkCache.add(source);
            if(wearMask)for(const auto& item:cards)
                if(!item.empty()&&item!=id)inkCache.add(HeadParts::source(manifest.parent_path(),item));
        }
        std::map<std::filesystem::path,std::vector<const ExternalPart*>> mixedSkin;
        std::map<const ExternalPart*,std::vector<unsigned char>> skinSamples;
        if(nativeHeadLight&&!pmx)for(auto& part:rig.parts){
            auto key=FaceKey(part.meshName);
            if(key=="body"||key=="m_body")mixedSkin[part.texture].push_back(&part);
        }
        using Finish=pmx_model::Finish;
        using Texel=pmx_model::Texel;
        struct Palette { int w{},h{};std::vector<Texel> pixels; };
        std::map<std::filesystem::path,Palette> palettes,maskedPalettes;
        std::map<std::pair<std::filesystem::path,Finish>,void*> shades,maskedShades;
        std::map<std::filesystem::path,std::pair<void*,void*>> hairMaps;
        std::map<Texel,void*> controls;
        size_t paletteBudget=8*1024*1024,uploadBudget=16*1024*1024;
        // Campus samples packed surface data even when there is no authored definition map.
        // A null texture can resolve to white (metallic and reflective). Share a neutral
        // sRGB texel per actor: linear diffuse bias 0.5, zero surface effects.
        auto texType=klass("Texture2D");
        Pin neutral(*this,require(objectNew_(texType),"Definition texture"));
        int dimOne=1,origin=0;void* dimsOne[]{&dimOne,&dimOne};
        Call(require(Method(texType,".ctor",2,false,{8,8}),"Texture2D ctor"),neutral.Get(),dimsOne);
        track(neutral.Get());
        float surface[]{.735357f,0,0,0};void* pixel[]{&origin,&origin,surface};
        invoke(neutral.Get(),"SetPixel",3,pixel);
        invoke(neutral.Get(),"Apply");
        // Campus reads uniform surface coefficients through a linear sample.
        // Encode once for Texture2D's default sRGB constructor, never bake lighting.
        auto surfaceControl=[&](int red,int green,int blue,int alpha){
            auto encode=[](int channel){
                float x=channel/255.f;
                return x<=.0031308f?12.92f*x:1.055f*std::pow(x,1.f/2.4f)-.055f;
            };
            Pin tex(*this,require(objectNew_(texType),"Surface coefficients"));
            Call(require(Method(texType,".ctor",2,false,{8,8}),"Texture2D ctor"),tex.Get(),dimsOne);
            track(tex.Get());
            float channels[]{encode(red),encode(green),encode(blue),alpha/255.f};
            void* args[]{&origin,&origin,channels};
            invoke(tex.Get(),"SetPixel",3,args);
            invoke(tex.Get(),"Apply");
            return tex.Get();
        };
        auto uploadMap=[&](const Palette& palette,auto transform,bool clampEdges=false,void** preview=nullptr)->void*{
            if(palette.pixels.empty()||palette.pixels.size()>uploadBudget)return nullptr;
            int width=palette.w,height=palette.h;
            std::vector<Texel> pixels(palette.pixels.size());
            std::transform(palette.pixels.begin(),palette.pixels.end(),pixels.begin(),transform);
            Pin tex(*this,require(objectNew_(texType),"Surface map"));
            void* dims[]{&width,&height};
            Call(require(Method(texType,".ctor",2,false,{8,8}),"Texture2D ctor"),tex.Get(),dims);
            track(tex.Get());
            // Some jaw UVs are within half a texel of the bottom edge.
            // Only the generated skin field should clamp, never the source atlas.
            if(clampEdges)if(auto wrap=On(tex.Get(),"set_wrapMode",1)){
                int clamp=1;void* args[]{&clamp};Call(wrap,tex.Get(),args);
            }
            Pin data(*this,array(klass("Color32"),pixels));void* args[]{data.Get()};
            invoke(tex.Get(),"SetPixels32",1,args);
            // Only an editable private face map must remain CPU-readable.
            bool release=!preview;
            void* finish[]{&yes,&release};invoke(tex.Get(),"Apply",2,finish);
            if(preview)*preview=pin(tex.Get());
            uploadBudget-=pixels.size();return tex.Get();
        };
        // Sampled at UV0 on Geo_Body skin, independent of the vertex selector.
        const bool skinNeck=nativeLight&&neckResponse==0;
        // Legacy cards use zero to select native neck fitting. A missing
        // mask must fall back to skin, never to a solid shadow.
        auto neckControl=neckResponse>=0?surfaceControl(neckResponse==0?128:neckResponse,
            skinNeck?skinGreen:4,skinNeck?0:7,0):nullptr;
        const int hairResponse=entry.value("hairResponse",hairSurface?(pmx?128:67):-1);
        const int packedAlpha=entry.value("hairBaseAlpha",pmx?0:-1);
        if(packedAlpha < -1||packedAlpha>255)throw std::runtime_error("Invalid hairBaseAlpha");
        // The old generated Live preset reused the body's neutral red
        // coefficient for face skin. Native linear face DefMap samples are
        // 188 around the nose. Legacy SCSP has steeper chin normals. Use
        // its measured transition range, retaining explicit overrides.
        const int requestedFace=entry.value("faceResponse",pmx||sekaiLighting?188:-1);
        const int faceResponse=entry.value("faceDefRed",tuning.value("faceBaseRed",
            legacyFace?(rig.profile=="SCSP"?205:188):requestedFace));
        const int hairGloss=entry.value("hairGloss",pmx?48:0);
        const int outline=entry.value("outlineWeight",pmx?96:0);
        const int strandSmoothing=entry.value("strandSmoothing",pmx?65:0);
        if(strandSmoothing<0||strandSmoothing>100)throw std::runtime_error("Invalid strand smoothing");
        driver.report["strandSmoothing"]=strandSmoothing;
        const int cheek=entry.value("cheekNormal",0);
        const int jaw=entry.value("faceOutline",outline?32:0);
        if(cheek<0||cheek>60||jaw<0||jaw>255)throw std::runtime_error("Invalid external face coefficients");
        if(hairResponse < -1||hairResponse>255||faceResponse < -1||faceResponse>255||
           hairGloss<0||hairGloss>255||outline<0||outline>255)
            throw std::runtime_error("Invalid external material coefficients");
        auto hairControl=hairResponse>=0?surfaceControl(hairResponse,32,0,hairGloss):nullptr;
        auto faceControl=faceResponse>=0?surfaceControl(faceResponse,128,0,0):nullptr;
        void* oralControl=nullptr;
        driver.report["surface"]={{"hair",hairResponse},{"face",faceResponse},{"gloss",hairGloss},{"outline",outline},{"faceOutline",jaw},{"cheekNormal",cheek}};
        // Keep the model visible when isolating its real-time shadow contribution.
        const bool castShadows=entry.value("castShadows",true);
        const bool twoSided=entry.value("twoSidedShadows",false);
        void *gpuHair=nullptr,*gpuEye=nullptr;
        HairField fieldGpu;
        auto scsp=rig.profile=="SCSP"?Scsp::Library::read(source):Scsp::Library{};
        // Keep the plane owners alive. Each material may belong to a different FBX.
        std::vector<Scsp::Library> headMaps;
        Json faceDonor;
        const Json* faceOwner=&entry;
        if(swapFace||swapHair){
            std::set<std::string> read{id};
            for(auto& card:{faceCard,hairCard})if(!card.empty()&&read.insert(card).second){
                auto donorFile=HeadParts::source(manifest.parent_path(),card);
                if(swapFace&&card==faceCard){
                    faceDonor=NeckFit::read(manifest.parent_path()/(card+".json"));
                    faceOwner=&faceDonor;
                }
                inkCache.add(donorFile);
                auto& lib=headMaps.emplace_back(Scsp::Library::read(donorFile));
                for(auto& [key,value]:lib.bindings){
                    if(key=="@ring")continue;
                    for(auto& p:parts){
                        int slot=HeadParts::role(p);
                        if((slot==HeadParts::Face&&faceCard==card)||(slot==HeadParts::Hair&&hairCard==card)){
                            auto stem=p.texture.stem().u8string();
                            if(Wearables::lower(p.meshName+"/"+std::string(stem.begin(),stem.end()))==key){
                                scsp.bindings[key]=value;break;
                            }
                        }
                    }
                }
            }
        }
        auto ring=scsp.find("@ring")[Scsp::Ring];
        if(!scsp.bindings.empty()&&target.count("Head")){
            auto& r=driver.rim;
            auto cam=klass("Camera"),head=target.at("Head").transform;
            r.head=pin(head);r.position=On(head,"get_position");
            r.view=Method(cam,"get_worldToCameraMatrix",0,false);
            r.projection=Method(cam,"get_projectionMatrix",0,false);
            if(r.position&&r.view&&r.projection&&fromType_(result_(r.view))==matrixClass&&
               fromType_(result_(r.projection))==matrixClass)
                r.main=Method(cam,"get_main",0,true);
        }
        if(entry.value("liveSurfaceGpu",false)&&reflectionGain>0){
#include "NativeLiveSurface.inl"
        }
        // Compute the jaw field and shared outline before either upload.
        // Keep authored masks separate from generated jaw fields.
        struct FaceFit {
            size_t jawCount{},fieldMatches{},central{},jawMatches{};
            std::vector<RigPoint> adjusted;
            std::vector<float> underside;
            SkinLight::JawContour jawContour;
        };
        std::map<const ExternalPart*,FaceFit> faceFits;
        std::map<const ExternalPart*,void*> sourceFaces;
        const bool customFace=requestedFace!=128||entry.contains("faceDefRed")||tuning.contains("faceBaseRed");
        SkinLight::JawSeam seam;
        const bool fitNeck=skinNeck&&entry.value("nativeThroatSlope",false)&&chin>1&&chin<1.85f;
        const bool sampledFace=nativeHeadLight&&liveLighting&&faceControl&&
            !referenceLight.samples.empty()&&entry.value("fitCentralLight",true)&&
            (pmx||sekaiLighting||rig.profile=="UMA"||rig.profile=="CGSS"||rig.profile=="MLTD");
        for(const auto& part:parts){
            if(!NativeFaceSkin(part,rig.profile))continue;
            auto label=part.meshName;for(auto& c:label)c=char(std::tolower((unsigned char)c));
            auto& [jawCount,fieldMatches,central,jawMatches,adjusted,underside,jawContour]=faceFits[&part];
            if(!scsp.bindings.empty()&&nativeLight&&liveFace&&faceControl&&templates.count("m_fce")&&
               part.uv.size()==part.vertices.size()&&entry.value("fitJawField",true)){
                auto key=Wearables::lower(label+"/"+textureName(part.texture.stem()));
                if(auto plane=scsp.find(key)[Scsp::Shade]){
                    const int lit=Scsp::faceShadeBase(*faceOwner,key,legacyFace,customFace,faceResponse);
                    Palette map{plane->w,plane->h,{}};
                    const FaceTuning::Values values{lit,tuning.value("jawDefStrength",1.f)};
                    map.pixels.resize(plane->data.size());
                    FaceTuning::render(values,plane->data,map.pixels.data());
                    void* preview=nullptr;
                    if(auto field=uploadMap(map,[](Texel v){return v;},plane->clampU&&plane->clampV,&preview)){
                        sourceFaces[&part]=field;
                        auto& live=driver.tuning;
                        if(live.maps.empty()){
                            live.target={SceneOf(GameObject(actor)),instance,++faceGeneration_};
                            live.current=live.initial=values;
                        }
                        live.maps.push_back({preview,nullptr,plane->data});
                        driver.report["sourceFaceShade"]={{"width",plane->w},{"height",plane->h},
                            {"binding",key},{"maskOnly",false},{"base",lit},{"strength",values.shade},
                            {"directionNeutral",false},{"selfShadowNeutral",false}};
                        if(entry.value("fitCentralLight",true))
                            central=FitScspFaceNormals(part,referenceLight,jawLight,
                                tuning.value("centralNormalStrength",1.f),tuning.value("jawNormalStrength",.65f),
                                adjusted,fieldMatches,jawMatches);
                        // A matched seam also protects the outline and nape weights.
                        // Locate it with original normals, without generating a jaw field.
                        auto lip=FaceLipAnchor(part);
                        if(lip[2]>=.035f&&(fitNeck||neckResponse<0))for(const auto& body:parts){
                            if(body.neckSurface||(neckResponse<0&&FaceKey(body.meshName).starts_with("bodyskin")))
                                seam.match(part,body,plan,part.normals,lip[1]);
                        }
                        continue;
                    }
                }
            }
            if(cheek&&!sampledFace){
                adjusted=part.normals;
                for(auto& n:adjusted){
                    float side=std::clamp((std::abs(n[0])-.10f)*6.f,0.f,1.f);
                    float front=std::clamp((n[2]-.65f)*4.f,0.f,1.f);
                    if(side*front<=0)continue;
                    n[0]*=1.f+.01f*cheek*side*front;
                    float d=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
                    for(auto& v:n)v/=d;
                }
            }
            if((contour||pmx)&&!sampledFace)jawCount=FitJawNormals(part,adjusted);
            float lipHeight=0;
            pmx_model::StaticFace fixed;
            const auto& sourceIds=driver.pmx.skin.tab.sourceIndices;
            const size_t index=&part-parts.data();
            const bool staticFace=pmx&&sampledFace&&index<sourceIds.size()&&fixed.identify(part,sourceIds[index]);
            const auto* skinIsland=staticFace?&fixed.skin:nullptr;
            if(faceControl&&templates.count("m_fce")&&liveLighting&&entry.value("fitCentralLight",true))
                central=FitCentralLight(part,adjusted,&referenceLight,&fieldMatches,&lipHeight,
                                        tuning.value("centralNormalStrength",1.f),sampledFace,fixed.anchor,skinIsland);
            if(staticFace&&fieldMatches){
                chin=std::min(chin,fixed.chin);
                driver.report["staticFaceLight"]=fieldMatches;
            }
            if(central&&!entry.contains("faceDefRed")&&entry.value("fitJawField",true))
                jawMatches=jawLight.fit(part,adjusted,underside,lipHeight,tuning.value("jawNormalStrength",.65f),
                                        staticFace?nullptr:&jawContour,skinIsland);
            if(!jawMatches||!(fitNeck||neckResponse<0))continue;
            for(const auto& body:parts){
                auto key=FaceKey(body.meshName);
                if(pmx){
                    auto kind=pmx_model::finish(body);
                    if(kind!=Finish::Neck&&kind!=Finish::Skin)continue;
                }else if(!body.neckSurface&&(neckResponse>=0||
                         (key!="m_body"&&key!="body"&&!key.starts_with("bodyskin"))))continue;
                seam.match(part,body,plan,adjusted,lipHeight);
            }
            seam.feather(part,lipHeight,underside,adjusted);

        }
        std::map<size_t,SurfaceFit::BrowMix> browMixes;
        if(!pmx&&rig.profile=="SCSP"){
            auto face=std::find_if(parts.begin(),parts.end(),[](auto& p){return FaceKey(p.meshName)=="face";});
            if(face!=parts.end())for(auto& p:parts)if(FaceKey(p.meshName).starts_with("eyebrow_")){
                auto peak=SurfaceFit::browClearance(p,*face,SurfaceFit::browForward(target),&browMixes[&p-parts.data()]);
                driver.report["browClearanceMm"][p.meshName]=peak*1000;
            }
        }
        std::vector<Outline::Routing> surfaces;
        surfaces.reserve(parts.size());
        bool needsDress=false;
        for(const auto& part:parts){
            const auto key=dressKey(part);
            auto& route=surfaces.emplace_back(Outline::route(inkCache.surface(part,key),
                dressBlend.contains(key),pmx?pmxMaskCandidates.contains(&part-parts.data()):
                CutoutHint(part.meshName,textureName(part.texture.stem()))));
            needsDress|=route.blend;
        }
#include "NativeAlphaSurface.inl"
        std::map<const Scsp::Plane*,void*> scspFields;
        const bool collectHair=rig.profile=="SCSP"&&gpuHair&&hairControl&&templates.count("m_hir")&&
            !wearMask&&!swapHair&&!swapFace&&fitSourceOutline&&!strands.used.empty();
        for(size_t nextPart=0;nextPart<parts.size();){
            const size_t partIndex=nextPart++;
            HairDraw draw;
            if(collectHair)draw.collect(partIndex,parts,strands.parts,fieldGpu,scsp,inkCache,dressKey,
                [&](size_t i){
                    const auto& route=surfaces.at(i);
                    return !route.source&&!route.blend&&!route.clip&&!route.probe&&
                        !faceFits.contains(&parts[i])&&!sourceFaces.contains(&parts[i])&&
                        (cloth.used.empty()||cloth.parts.at(i).links.empty())&&
                        (tensile.used.empty()||tensile.parts.at(i).links.empty());
                });
            const bool grouped=!draw.slices.empty();
            if(grouped){
                nextPart=partIndex+draw.slices.size();
                // The contact solver is already prepared. Only its final
                // render destinations change, never the simulated vertices.
                auto& stream=strands.parts.at(partIndex);
                stream.count=draw.geometry.vertices.size();
                stream.links=std::move(draw.links);
            }
            auto& part=grouped?draw.geometry:parts[partIndex];
            auto reflectionUV=[&]() -> const auto& {
                return grouped?draw.reflection:fieldGpu.strandUV.at(&part);
            };
            if(part.vertices.empty())continue;
            if(rig.profile=="SCSP"&&liveFace&&duplicateOral.contains(partIndex)&&FaceKey(part.meshName)=="mouth_inner"){
                driver.report["duplicateCavityTriangles"]=part.triangles.size()/3;
                continue;
            }
            bool reflection=layers&&part.meshName=="ExternalEyeReflection";
            if(reflection&&(gpuEye||!templates.count("m_hirco")))continue;
            auto label=part.meshName;for(auto& c:label)c=char(std::tolower((unsigned char)c));
            using PS=ExternalPart::PmxSurface;
            auto surfaceKind=part.pmxSurface;
            const auto finishKind=pmx?pmx_model::finish(part):Finish::Fabric;
            bool hair=pmx?surfaceKind==PS::Hair:label.find("hair")!=std::string::npos||(swapHair&&HeadParts::role(part)==HeadParts::Hair);
            bool white=pmx?surfaceKind==PS::White:label=="externalsclera"||label=="eyes"||label.starts_with("eyesclera_");
            bool iris=pmx?surfaceKind==PS::Iris:label=="externaliris";
            // Keep native gaze, iris morphs and eye-white stencil writers
            // independent of SEKAI's already skinned face sections.
            const auto eyeLayer=EyeHighlight::classify(rig.profile,part.authoredName);
            const bool sekaiEye=eyeLayer!=EyeHighlight::Layer::None;
            const bool sekaiHighlight=eyeLayer==EyeHighlight::Layer::Highlight;
            const auto eyeRoute=sekaiEye?EyeHighlight::route(eyeLayer,templates.contains("m_eye"),
                templates.contains("m_ehl"),templates.contains("m_hirco")):EyeHighlight::Route{};
            if(sekaiHighlight&&!eyeRoute.material){
                driver.report["skippedEyeHighlights"].push_back(part.authoredName);
                continue;
            }
            // Direct SCSP imports retain the three oral surfaces that the
            // older exporter grouped as M_Face. Keep their individual morphs
            // but select the same face template, without skin or jaw fitting.
            const bool oral=rig.profile=="SCSP"&&
                (label=="mouth_inner"||label=="tongue"||label=="teeth");
            bool face=pmx?surfaceKind==PS::Face:sekaiEye||oral||iris||label=="externalsclera"||!hair&&(label=="face"||label=="m_face"||label=="m_head"||label=="m_mayu");
            bool detail=pmx?(surfaceKind==PS::Detail||surfaceKind==PS::Glint||surfaceKind==PS::Shadow):label.find("eye")!=std::string::npos||label.find("line")!=std::string::npos||label.find("brow")!=std::string::npos;
            if(!pmx&&(label.starts_with("eyeglass")||label.starts_with("eyelens")))detail=false;
            if(sekaiEye)detail=false;
            const auto& route=surfaces.at(partIndex);
            const auto* surface=route.source;
            const auto* sourceInk=pmx?nullptr:inkCache.find(part,dressKey(part));
            const bool boundDress=route.blend;
            const bool translucent=!pmx&&!hair&&!face&&!detail&&!white&&!reflection&&!part.neckSurface&&
                (boundDress||(!surface&&!route.probe&&SurfaceFit::blendHint(part)))&&
                alphaSurface(part.texture,boundDress&&dressTemplate,surface!=nullptr);
            const bool litDress=translucent&&boundDress&&dressTemplate;
            const bool blendInk=litDress&&route.blendInk(sourceInk)&&property(dressTemplate,"_InkScale");
            const bool opaqueFabric=!translucent&&!part.neckSurface&&!reflection&&!hair&&!face&&!detail&&!white&&!iris&&
                (pmx?surfaceKind==PS::Body&&finishKind==Finish::Fabric&&!pmx_model::translucentOverlay(part,rig):
                 route.opaqueFabric()&&!label.starts_with("bodyskin")&&label!="body_hand");
            FabricSides sides;
            auto* edge=fitSourceOutline&&pmx&&partIndex<pmxOutlines.size()&&
                pmxOutlines[partIndex].valid&&pmxOutlines[partIndex].scale.size()==part.vertices.size()?
                &pmxOutlines[partIndex]:nullptr;
            auto panel=!strands.used.empty()&&!strands.parts.at(partIndex).links.empty()?&strands.parts.at(partIndex):
                !cloth.used.empty()?&cloth.parts.at(partIndex):!tensile.used.empty()?&tensile.parts.at(partIndex):nullptr;
            if(opaqueFabric){
                auto mask=skinSamples.find(&part);
                sides.append(part,panel,cloth,mask==skinSamples.end()?nullptr:&mask->second,
                             edge?&edge->scale:nullptr);
            }
            Pin child(*this,makeChild(rootTransform,"ExternalMesh"));
            const bool stand=part.attachment==ExternalPart::Attachment::Stand;
            if(part.attachment!=ExternalPart::Attachment::None){
                auto marker=manifest.parent_path()/(id+(stand?".stand-on":".wings-off"));
                bool visible=(!stand)!=std::filesystem::exists(marker);
                auto active=require(On(child.Get(),"SetActive",1),"Attachment SetActive");
                driver.attachments.push_back({pin(child.Get()),active,marker,!stand,visible});
                if(!visible)invoke(child.Get(),"SetActive",1,off);
            }
            auto renderer=component(child.Get(),"SkinnedMeshRenderer");
            auto& pmxDriver=driver.pmx;
            bool sourceSkin=pmx&&partIndex<pmxDriver.skin.tab.sourceIndices.size();
            Pin mesh(*this,require(objectNew_(klass("Mesh")),"Mesh"));
            invoke(mesh.Get(),".ctor");track(mesh.Get());
            if(part.vertices.size()>65535){int fmt=1;void* args[]{&fmt};invoke(mesh.Get(),"set_indexFormat",1,args);}
            auto set=[&](void* obj,const char* name,void* val){void* args[]{require(val,name)};invoke(obj,name,1,args);};
            Pin verts(*this,array(klass("Vector3"),part.vertices));
            Pin uv(*this,array(klass("Vector2"),part.uv));
            auto nose=rig.profile=="SCSP"&&liveFace&&entry.value("fitJawInk",true)?
                NoseInkTriangles(part):std::vector<int>{};
            const bool independentEye=white||iris||reflection||sekaiEye||(pmx&&surfaceKind==PS::Glint);
            const auto eyeView=independentEye?EyeVisibility::orient(part.vertices,part.triangles):EyeVisibility::Sheet{};
            const auto& indices=eyeView.indices.empty()?(nose.empty()?part.triangles:nose):eyeView.indices;
            Pin tris(*this,array(Class("System","Int32"),indices));
            set(mesh.Get(),"set_vertices",verts.Get());set(mesh.Get(),"set_uv",uv.Get());set(mesh.Get(),"set_triangles",tris.Get());
            if(!strands.used.empty()&&!strands.parts.at(partIndex).links.empty()){
                auto& panel=strands.parts.at(partIndex);
                panel.mesh=pin(mesh.Get());panel.buffer=pin(verts.Get());
                strands.write=require(On(mesh.Get(),"set_vertices",1),"Hair vertices");
            }else if(!cloth.used.empty()){
                auto& panel=cloth.parts.at(partIndex);
                if(!panel.links.empty()){
                    panel.mesh=pin(mesh.Get());panel.buffer=pin(verts.Get());
                    cloth.write=On(mesh.Get(),"set_vertices",1);
                }
            }else if(!tensile.used.empty()){
                auto& panel=tensile.parts.at(partIndex);
                if(!panel.links.empty()){
                    panel.mesh=pin(mesh.Get());panel.buffer=pin(verts.Get());
                    tensile.write=require(On(mesh.Get(),"set_vertices",1),"Panel vertices");
                }
            }
            // Visibility is view-dependent. A single main-camera decision
            // also disables the mirror. Only fall back for collapsed sheets.
            if(!eyeView.valid&&(white||iris||reflection||sekaiEye)&&target.count("Head")){
                auto& g=driver.eyeVisibility;
                if(!g.head){
                    auto& h=target.at("Head");
                    g.head=pin(h.transform);g.bind=h.bind;
                    g.main=Method(klass("Camera"),"get_main",0,true);
                    g.inverse=On(h.transform,"get_worldToLocalMatrix");
                    g.hide=On(renderer,"set_forceRenderingOff",1);
                    if(!g.hide){g.hide=On(renderer,"set_enabled",1);g.useEnabled=true;}
                    driver.report["rearEyeApi"]={bool(g.main),bool(g.inverse),bool(g.hide),g.useEnabled};
                }
                if(g.main&&g.inverse&&g.hide)g.renderers.push_back(pin(renderer));
                driver.report["rearEyeLayers"]=g.renderers.size();
            }
            if(planeGaze&&(reflection||label=="eyes"||label.starts_with("eyesclera_"))){
                auto& plane=driver.planes.emplace_back();
                if(!plane.fit(part))throw std::runtime_error("Invalid iris UV projection");
                if(reflection)for(auto& eye:driver.planes)if(eye.side==plane.side){
                    plane.center=eye.center;break;
                }
                plane.mesh=pin(mesh.Get());plane.buffer=pin(uv.Get());
                plane.set=require(On(mesh.Get(),"set_uv",1),"Mesh.uv");
                driver.report["gaze"]["uvPlanes"]=driver.planes.size();
            }


            std::array<unsigned char,4> vc=hair?std::array<unsigned char,4>{49,16,15,0}:face||detail?std::array<unsigned char,4>{81,0,0,0}:std::array<unsigned char,4>{0,9,15,144};
            const bool eyeSheet=sekaiEye||(liveFace&&(white||iris));
            const bool eyeTemplate=sekaiEye?eyeRoute.material!=nullptr:eyeSheet&&templates.count("m_eye");
            if(eyeTemplate)vc={136,128,0,0};
            // SCSP M_Face is the isolated oral mesh. Keep eye/line overlays
            // and the oral surfaces out of the silhouette pass.
            bool faceSkin=faceFits.contains(&part);
            bool styledHair=hair&&hairControl&&templates.count("m_hir");
            bool styledFace=faceSkin&&faceControl&&templates.count("m_fce");
            auto [jawCount,fieldMatches,central,jawMatches,adjusted,underside,jawContour]=
                faceSkin?std::move(faceFits.at(&part)):FaceFit{};
            auto seamCorners=seam.find(part);
            const size_t eyeNormals=eyeView.valid&&eyeTemplate&&rig.profile=="SCSP"&&
                label.starts_with("eyesclera_")?sclera.fit(part,adjusted):0;
            const bool oralLight=liveFace&&nativeLight&&faceControl&&templates.count("m_fce")&&
                (oral||(rig.profile=="SCSP"&&label=="m_face"))&&entry.value("fitCentralLight",true)&&
                FitOralLight(part,referenceLight,adjusted);
            if(oralLight&&!oralControl)oralControl=surfaceControl(188,128,0,0);
            if(pmx&&hair&&strandSmoothing)
                adjusted=pmx_model::strandNormals(part,strandSmoothing*.01f);
            if(styledHair)vc={0,16,7,0};
            if(pmx&&hair)vc={66,16,15,0};
            if(pmx&&finishKind==Finish::Skin)vc={81,0,15,144};
            if(pmx&&finishKind==Finish::Neck){
                vc={0,4,7,0};
                if(nativeLight){vc[0]=81;vc[1]=0;}
            }
            const bool brow=label=="m_mayu"||label.starts_with("eyebrow")||(pmx&&(part.authoredName=="眉"||part.authoredName=="眉毛"));
            const bool lash=label.starts_with("eyelash")||(pmx&&(part.authoredName=="睫"||part.authoredName=="睫毛"));
            const bool line=brow||lash||label=="faceline";
            // Outline membership is independent of lighting-normal fitting.
            // Preserve legacy opt-outs and keep overlays out of the hull.
            const bool known=TranslatorFit::profiles.contains(rig.profile);
            const bool bodyShell=translucent?blendInk:pmx?(surfaceKind==PS::Body||surfaceKind==PS::Skin):
                (known||contour||entry.contains("clothOutlineWidth"))&&
                !hair&&!face&&!detail&&!white&&!iris&&!reflection&&!line;
            const bool fine=pmx&&(finishKind==Finish::Metal||finishKind==Finish::Feather);
            const int hairWidth=entry.value("hairOutlineWidth",
                outline||(known&&!entry.contains("outlineWeight"))?int(vc[2]&15):0);
            const int faceWidth=entry.value("faceOutlineWidth",
                jaw||(known&&!entry.contains("outlineWeight")&&!entry.contains("faceOutline"))?15:0);
            const int clothWidth=route.noInk(sourceInk)?0:
                entry.value("clothOutlineWidth",fine?6:finishKind==Finish::Neck?7:12);
            if(hairWidth<0||hairWidth>15||faceWidth<0||faceWidth>15||clothWidth<0||clothWidth>15)
                throw std::runtime_error("Invalid outline width");
            vc[2]=ShellWidth(vc[2],hair?hairWidth:bodyShell?clothWidth:0);
            if(hair||faceSkin){
                int rimLight=entry.value(hair?"hairRimLevel":"faceRimLevel",(hair?outline:jaw)>>4);
                if(faceSkin&&rig.profile=="SCSP"&&scsp.find(label+"/"+textureName(part.texture.stem()))[Scsp::RimGreen])
                    rimLight=Scsp::faceRim(rimLight,jaw,entry.contains("faceRimLevel"));
                if(rimLight<0||rimLight>15)throw std::runtime_error("Invalid rim level");
                vc[3]=static_cast<unsigned char>((rimLight<<4)|((hair?outline:jaw)&15));
            }
            std::vector<std::array<unsigned char,4>> colors(part.vertices.size(),vc);
            auto [shadeMap,rimMap,lineMap,specMap,greenMap,eyeBase,eyeHigh,unusedRing]=scsp.bindings.empty()||part.uv.size()!=colors.size()
                ?Scsp::Binding{}:scsp.find(label+"/"+textureName(part.texture.stem()));
            if(faceSkin)shadeMap=nullptr;
            if(lineMap&&(faceSkin||hair||bodyShell)){
                int width=faceSkin?faceWidth:hair?hairWidth:clothWidth;
                for(size_t i=0;i<colors.size();++i)
                    colors[i][2]=ShellWidth(colors[i][2],lineMap->level(part.uv[i],width));
            }else if(faceSkin&&faceWidth){
                for(size_t i=0;i<colors.size();++i){
                    // Native face blue channel spans 0..15. Fade to zero on
                    // front-facing features rather than outlining each eyelid.
                    const auto& n=part.normals[i];
                    float edge=std::clamp((.99f-n[2])*6.f,0.f,1.f);
                    if(central&&!sourceFaces.contains(&part)){
                        auto p=part.vertices[i];
                        float lateral=std::clamp((std::abs(p[0])-.018f)/.024f,0.f,1.f);
                        float jawEdge=std::clamp((-n[1]-.30f)/.35f,0.f,1.f);
                        edge*=std::max(lateral,jawEdge*.5f);
                    }
                    colors[i][2]=ShellWidth(colors[i][2],int(faceWidth*edge));
                }
            }
            if(liveFace&&faceSkin&&faceWidth){
                // Do not extrude a second dark lip line over the animated rim.
                for(const auto& m:part.morphs)if(m.name=="mouth_024"){
                    for(size_t i=0;i<colors.size();++i){
                        const auto& delta=m.delta[i];
                        float travel=std::abs(delta[0])+std::abs(delta[1])+std::abs(delta[2]);
                        float keep=std::clamp(1.f-travel/.007f,0.f,1.f);
                        colors[i][2]=ShellWidth(colors[i][2],int((colors[i][2]&15)*keep));
                    }
                }
            }
            // Native skin uses a different material selector from clothing. Resolve
            // the head/neck region from remapped bones, independent of the pose.
            size_t neckVertices=0;
            const bool bodyAtlas=label.starts_with("bodyskin")||label=="body"||label=="m_body";
            if(bodyAtlas||(bodyShell&&(finishKind==Finish::Skin||label=="body_hand"))){
                for(size_t v=0;v<part.skin.size();++v){
                    const auto& w=part.skin[v];
                    float handWeight=0,neckWeight=0;
                    for(int j=0;j<4;++j)if(w.weight[j]>0){
                        const auto& key=plan.targets.at(w.index[j]);
                        if(key=="Head"||key=="Neck")neckWeight+=w.weight[j];
                        if(key.starts_with("LeftHand")||key.starts_with("RightHand"))handWeight+=w.weight[j];
                    }
                    const int handWidth=std::min(3,clothWidth);
                    if(bodyShell&&handWeight>.5f)colors[v][2]=ShellWidth(colors[v][2],handWidth);
                    if(bodyAtlas&&contour&&handWeight>.5f){
                        colors[v]={81,0,ShellWidth(colors[v][2],handWidth),144};
                        // Suppress the inverted hull inside tight interdigital
                        // folds only. Retain the authored silhouette at tips.
                        if(rig.profile=="CGSS"||rig.profile=="UMA"){
                            float proximal=0;
                            for(int j=0;j<4;++j)if(w.weight[j]>0){
                                auto& key=plan.targets.at(w.index[j]);
                                if(key.find("Hand")!=std::string::npos&&key.ends_with("1")
                                   &&key.find("Thumb")==std::string::npos)proximal+=w.weight[j];
                            }
                            float keep=std::clamp(1.f-3.f*proximal,0.f,1.f);
                            colors[v][2]=ShellWidth(colors[v][2],int(handWidth*keep));
                            colors[v][3]=static_cast<unsigned char>(144*keep);
                        }
                    }
                    if(bodyAtlas&&neckWeight>.5f){
                        colors[v]={81,0,ShellWidth(colors[v][2],bodyShell?clothWidth:0),48};
                        if(contour){
                            float edge=std::clamp(((adjusted.empty()?part.normals[v]:adjusted[v])[1]+.84f)/.69f,0.f,1.f);
                            if(seamCorners&&seamCorners->contains(int(v)))edge=0;
                            colors[v][2]=ShellWidth(colors[v][2],int((colors[v][2]&15)*edge+.5f));
                            colors[v][3]=static_cast<unsigned char>(48.f*edge+.5f);
                        }
                        ++neckVertices;
                    }
                }
            }
            // The face owns the contour at a matched head/neck boundary.
            if(bodyShell&&seamCorners)for(const auto& [index,normal]:*seamCorners){
                auto& blue=colors.at(index)[2];
                blue=ShellWidth(blue,0);
            }
            // Do not reclassify the hand, neck seam, facial overlays or cloth
            // physics. The old mask and final fold guard bound the new ink.
            Outline::Stats inkStats;
            const bool mixed=(nativeLight||(sekaiLighting&&seamCorners))&&!pmx&&(label=="body"||label=="m_body");
            auto fitInk=[&](const std::vector<unsigned char>* skin){
                if(!fitSourceOutline||(!bodyShell&&!hair&&!faceSkin)||translucent||line)return;
                Outline::Options ink;
                ink.hair=hair;
                ink.fabric=bodyShell&&!part.neckSurface&&!label.starts_with("bodyskin")&&label!="body_hand"&&
                    (!pmx||finishKind==Finish::Fabric)&&(!mixed||skin);
                ink.protect=skin;
                ink.fixedWidth=entry.contains(hair?"hairOutlineWidth":faceSkin?"faceOutlineWidth":"clothOutlineWidth");
                ink.mask=lineMap!=nullptr;
                ink.pmx=edge;
                if(!pmx){
                    ink.reference=rig.profile=="UMA"?.325f:rig.profile=="MLTD"?.0005f:.0006f;
                    ink.source=sourceInk;
                    ink.authoredFabric=surface!=nullptr;
                    if(!ink.source&&(ink.hair||ink.fabric))ink.tint=inkCache.tint(part.texture);
                }
                inkStats=Outline::fit(part,ink,colors);
            };
            if(!mixed)fitInk(nullptr);
            auto hull=BuildOutline(part,colors,hair&&strandSmoothing?strandSmoothing*.01f:1.f,bodyShell);
            const bool shell=hull.active!=0;
            const bool trackSurface=panel&&panel->mesh&&!panel->links.empty()&&
                !hair&&!face&&!detail&&!reflection&&!part.neckSurface;
            if(shell){
                Pin tangentData(*this,array(klass("Vector4"),hull.tangents));
                set(mesh.Get(),"set_tangents",tangentData.Get());
                if(trackSurface){
                    panel->tangentBuffer=pin(tangentData.Get());
                    panel->setTangents=require(On(mesh.Get(),"set_tangents",1),"Cloth tangents");
                }
            }
            // Body atlas classification needs the unmodified texture. Defer
            // the two streams only on mixed surfaces, never upload twice.
            // SCSP skin and clothing use distinct atlases. Share uploaded
            // controls across the neck split and meshes using the same UVs.
            void* sourceField=nullptr;
            auto plane=shadeMap?shadeMap:specMap;
            const int fieldWidth=plane?plane->w:512,fieldHeight=plane?plane->h:512;
            Scsp::NeckFill fill;
            if(skinNeck&&rig.profile=="SCSP"&&part.neckSurface&&neckStrength>0)
                fill=Scsp::missingNeck(part,plan,fieldWidth,fieldHeight,shadeMap);
            if(nativeLight&&(plane||fill.filled)){
                // Keep the shared atlas immutable. Hands and clothing can reuse
                // the same UVs as the neck on other parts of this model.
                void* localField=nullptr;
                auto& field=fill.filled?localField:scspFields[plane];
                if(!field){
                    Palette map{fieldWidth,fieldHeight,{}};
                    map.pixels.reserve(map.w*map.h);
                    if(shadeMap){
                        const auto& bytes=plane->data;
                        auto neck=scsp.neckField(*plane,rig,plan);
                        for(size_t i=0;i<bytes.size();++i)map.pixels.push_back(SkinLight::definition(
                            Scsp::bodyShadowRed(bytes[i],neckStrength,neck.empty()?0.f:neck[i]),skinGreen));
                    }else if(specMap){
                        const auto& bytes=plane->data;
                        for(size_t i=0;i<bytes.size();i+=3)
                            map.pixels.push_back({SkinLight::encode(127.5f),SkinLight::encode(bytes[i]),
                                                  SkinLight::encode(bytes[i+1]),bytes[i+2]});
                    }else map.pixels.assign(map.w*map.h,SkinLight::definition(127.5f,skinGreen));
                    for(size_t i=0;i<fill.amount.size();++i)if(fill.amount[i]>0)
                        map.pixels[i][0]=SkinLight::encode(fill.red(i,neckStrength));
                    field=uploadMap(map,[](Texel v){return v;},plane&&plane->clampU&&plane->clampV);
                }
                sourceField=field;
            }
            if(part.neckSurface&&rig.profile=="SCSP")driver.report["neckShade"].push_back({
                {"source",shadeMap!=nullptr},{"authored",fill.authored},{"filled",sourceField?fill.filled:0},
                {"uploaded",sourceField!=nullptr}});
            SkinLight::Body skinBand;
            size_t handLight=0,coplanarDepth=0;
            std::vector<int> rimKeys;
            size_t seamNormals=0;
            const bool fittedFaceNormals=sampledFace&&faceSkin&&fieldMatches&&
                (tuning.value("centralNormalStrength",1.f)>0||
                 (jawMatches&&tuning.value("jawNormalStrength",.65f)>0));
            auto uploadLighting=[&]{
                if(nativeHeadLight&&(!part.neckSurface||fitNeck)&&(pmx?(finishKind==Finish::Skin||finishKind==Finish::Neck):
                   mixed||label.starts_with("bodyskin")||label=="body_hand")){
                    auto samples=mixed?&skinSamples[&part]:nullptr;
                    if(sekaiLighting&&mixed&&seamCorners)
                        driver.report["sekaiNeckSamples"]=SekaiFace::extendNeck(part,plan,*seamCorners,*samples);
                    if(mixed&&samples->size()==colors.size())fitInk(samples);
                    skinBand.fit(part,plan,target,samples,!sourceField&&(fitNeck||neckResponse<0)?chin:0,adjusted,
                                 tuning.value("wristNormalStrength",.38f),tuning.value("elbowNormalStrength",.38f),!nativeLight);
                    if(nativeLight)handLight=FitHandLight(part,plan,samples,hull,clothWidth,colors,adjusted,skinBand.coverage);
                    if(handLight||inkStats.width){
                        hull.active=0;hull.peak=0;
                        for(const auto& color:colors){
                            if(color[2]&15)++hull.active;
                            hull.peak=std::max(hull.peak,int(color[2]&15));
                        }
                    }
                    // A collar can pass the original neck bone split. Preserve
                    // its authored lighting normals and the outline channels.
                    if(part.neckSurface&&samples&&samples->size()==colors.size()){
                        for(size_t i=0;i<colors.size();++i)if(!(*samples)[i]){
                            colors[i][0]=vc[0];colors[i][1]=vc[1];
                            if(!adjusted.empty())adjusted[i]=part.normals[i];
                        }
                    }
                    for(size_t i=0;i<skinBand.coverage.size();++i)if(skinBand.coverage[i]>.01f){
                        colors[i][0]=81;colors[i][1]=0;
                    }
                }
                // NativeDrawStreams also uses adjusted when repacking indexed meshes.
                // Never discard a sampled face when there is no authored SCSP mask.
                if((faceSkin&&!sourceFaces.contains(&part)&&!fittedFaceNormals)||part.neckSurface||
                   (pmx&&finishKind==Finish::Neck))adjusted.clear();
                if(pmx&&nativeLight&&seamCorners&&entry.value("joinNeckNormals",true)&&
                   (tuning.value("centralNormalStrength",1.f)>0||tuning.value("jawNormalStrength",.65f)>0))
                    seamNormals=pmx_model::joinJaw(part,*seamCorners,adjusted,skinBand.neck,colors);
                if(!pmx&&sampledFace&&seamCorners&&
                   (faceSkin?fittedFaceNormals:!skinBand.neck.empty())&&entry.value("joinNeckNormals",true)&&
                   (tuning.value("centralNormalStrength",1.f)>0||tuning.value("jawNormalStrength",.65f)>0)){
                    seamNormals=seam.join(part,adjusted,mixed?&skinSamples[&part]:nullptr);
                    if(sekaiLighting&&mixed&&seamNormals)
                        SekaiFace::SurfaceFit::seal(*seamCorners,skinSamples[&part],skinBand.neck,colors);
                }
                Pin normals(*this,array(klass("Vector3"),adjusted.empty()?part.normals:adjusted));
                set(mesh.Get(),"set_normals",normals.Get());
                if(trackSurface){
                    panel->prepareFrames(part,adjusted.empty()?part.normals:adjusted,hull.tangents);
                    panel->normalBuffer=pin(normals.Get());
                    panel->setNormals=require(On(mesh.Get(),"set_normals",1),"Cloth normals");
                }
                if(rimMap)for(size_t i=0;i<colors.size();++i){
                    auto& a=colors[i][3];
                    a=static_cast<unsigned char>((rimMap->level(part.uv[i],vc[3]>>4)<<4)|(a&15));
                }
                coplanarDepth=sides.biasCoplanarShell(part,colors,hull.active);
                Pin colorArray(*this,array(klass("Color32"),colors));
                set(mesh.Get(),"set_colors32",colorArray.Get());
                if(rimMap&&greenMap&&driver.rim.main&&(vc[3]>>4)){
                    ExternalDriver::Rim::Part stream;
                    int peak=vc[3]>>4;
                    for(size_t i=0;i<colors.size();++i){
                        auto level=[&](const Scsp::Plane* map){
                            return static_cast<unsigned char>((map->level(part.uv[i],255)*peak+7)/15);
                        };
                        auto g=level(greenMap),r=level(rimMap);
                        if(g!=r)stream.vertices.push_back({static_cast<unsigned>(i),g,r});
                    }
                    if(!stream.vertices.empty()){
                        rimKeys.assign(colors.size(),-1);
                        for(auto& v:stream.vertices)rimKeys[v.index]=(int(v.green)<<8)|v.red;
                        stream.count=colors.size();stream.mesh=pin(mesh.Get());stream.buffer=pin(colorArray.Get());
                        stream.write=require(On(mesh.Get(),"set_colors32",1),"SCSP rim colors");
                        driver.rim.parts.push_back(std::move(stream));
                    }
                }
            };
            if(!mixed)uploadLighting();
            std::vector<RigWeight> nape;
            size_t napeCorners=!pmx&&pose.links.empty()&&fitNeck&&!mixed&&entry.value("joinNeckNormals",true)?
                seam.easeNape(part,plan,nape):0;
#include "NativeDrawStreams.inl"
            std::map<std::string,int> seen;
            for(const auto& morph:part.morphs){
                if(FaceKey(morph.name).starts_with("mid_eye_"))continue;
                auto label=morph.name;auto suffix=seen[label]++;
                if(suffix)label+="_"+std::to_string(suffix);
                Pin name(*this,NewManagedString(label.c_str()));
                auto role=FaceKey(morph.name);
                auto addFrame=[&](float at,const std::vector<RigPoint>& delta){
                    Pin data(*this,packedArray(klass("Vector3"),delta));
                    void* args[]{name.Get(),&at,data.Get(),nullptr,nullptr};
                    invoke(mesh.Get(),"AddBlendShapeFrame",5,args);
                };
                if(role=="eye_l_close"||role=="eye_r_close"){
                    for(auto& m:part.morphs)if(FaceKey(m.name)=="mid_"+role){
                        addFrame(50.f,m.delta);break;
                    }
                }
                if((rig.profile=="CGSS"||rig.profile=="UMA")&&role.starts_with("mouth_")
                   &&std::any_of(morph.delta.begin(),morph.delta.end(),[](auto p){return p[2]<-.015f;})){
                    auto middle=morph.delta;
                    for(auto& p:middle){
                        bool strip=p[2]<-.015f;
                        for(auto& x:p)x*=.16f;
                        if(strip)p[2]=std::min(p[2],-.013f);
                    }
                    addFrame(16.f,middle);
                }
                Pin positions(*this,packedArray(klass("Vector3"),morph.delta));
                if(sourceSkin)std::memset(arrayData(positions.Get()),0,morph.delta.size()*sizeof(RigPoint));
                float weight=100.f;void* args[]{name.Get(),&weight,positions.Get(),nullptr,nullptr};
                invoke(mesh.Get(),"AddBlendShapeFrame",5,args);
                for(int side=0;side<GripChannels::count;++side)if(morph.name==GripChannels::names[side]){
                    int index=Int(mesh.Get(),"get_blendShapeCount")-1;
                    if(index>=0)grip.links.push_back({pin(renderer),index,side});
                    if(side<2)continue;
                    auto& tip=grip.tips[side-2];
                    constexpr const char* digits[]{"Index3","Middle3","Ring3","Pinky3","Pinky1"};
                    std::string bone=std::string(side%2?"RightHand":"LeftHand")+digits[side/2-1];
                    auto hinge=bone;
                    if(hinge.back()=='3')hinge.back()='2';
                    auto pad=std::find_if(part.morphs.begin(),part.morphs.end(),[&](auto& m){
                        return m.name==GripChannels::names[side%2];
                    });
                    // Match the renderer's skinning, including palm and web influences.
                    for(size_t j=0;j<part.skin.size();++j){
                        const auto& w=part.skin[j];
                        if(morph.delta[j][1]==0)continue;
                        auto& primary=plan.targets.at(w.index[0]);
                        if(primary!=bone&&primary!=hinge)continue;
                        for(int k=0;k<4;++k)if(w.weight[k]>0){
                            auto& joint=grip.joints[w.index[k]];
                            const auto& targetBone=plan.bones.at(w.index[k]);
                            if(!joint.bone){joint.bone=pin(targetBone.transform);joint.bind=targetBone.bind;}
                        }
                        tip.push_back({part.vertices[j],pad==part.morphs.end()?RigPoint{}:pad->delta[j],morph.delta[j][1],w});
                    }
                }
                if(sekaiActive&&SekaiFace::internal(role)){
                    int index=Int(mesh.Get(),"get_blendShapeCount")-1;
                    if(index>=0)driver.links.push_back({pin(renderer),-1,index,-1,role,-1,-1});
                    continue;
                }
                auto channel=channels.find(FaceRole(morph.name));
                if(channel!=channels.end()){
                    int index=Int(mesh.Get(),"get_blendShapeCount")-1;
                    if(index>=0){
                        static const std::map<std::string,std::string> alternate{
                            {"mouth_024","mouth_032"},{"mouth_025","mouth_020"},
                            {"mouth_021","mouth_018"},{"mouth_023","mouth_008"},{"eye_003","eye_002"}};
                        auto other=alternate.find(channel->first);
                        int alt=other!=alternate.end()&&channels.count(other->second)?channels.at(other->second):-1;
                        static const std::map<std::string,std::string> soft{
                            {"mouth_024","mouth_019"},{"mouth_025","mouth_015"},
                            {"mouth_021","mouth_010"},{"mouth_023","mouth_007"}};
                        auto candidate=soft.find(channel->first);
                        int subtle=candidate!=soft.end()&&channels.count(candidate->second)?channels.at(candidate->second):-1;
                        if(driver.liveFace&&!pmx&&channel->first.starts_with("mouth_"))alt=subtle=-1;
                        driver.links.push_back({pin(renderer),channel->second,index,-1,channel->first,alt,subtle});
                    }
                }
            }
            // Appended frames never change authored indices or weights.
            if(teeth.part==&part&&driver.face){
                const int first=Int(mesh.Get(),"get_blendShapeCount");
                for(int k=0;k<ScspTeeth::Count;++k){
                    Pin name(*this,NewManagedString(ScspTeeth::names[k]));
                    Pin data(*this,packedArray(klass("Vector3"),teeth.offsets[k]));
                    float at=100.f;
                    void* args[]{name.Get(),&at,data.Get(),nullptr,nullptr};
                    invoke(mesh.Get(),"AddBlendShapeFrame",5,args);
                }
                if(Int(mesh.Get(),"get_blendShapeCount")==first+ScspTeeth::Count){
                    driver.teeth.renderer=pin(renderer);
                    driver.teeth.first=first;
                    driver.report["teethFit"]="scspFoldedArches";
                }
            }
            // Append after all authored frames so their indices and weights stay unchanged.
            if(auto it=browMixes.find(partIndex);it!=browMixes.end()&&!it->second.channels.empty()
               &&driver.face&&!seen.contains("GakuActors_BrowDepth")){
                auto& mix=it->second;
                std::vector<RigPoint> lift(part.vertices.size(),{0,0,mix.forward*SurfaceFit::BrowMix::range});
                Pin name(*this,NewManagedString("GakuActors_BrowDepth"));
                Pin data(*this,array(klass("Vector3"),lift));
                float at=100.f;
                void* args[]{name.Get(),&at,data.Get(),nullptr,nullptr};
                int index=Int(mesh.Get(),"get_blendShapeCount");
                invoke(mesh.Get(),"AddBlendShapeFrame",5,args);
                if(Int(mesh.Get(),"get_blendShapeCount")==index+1)
                    driver.brows.push_back({std::move(mix),pin(renderer),index});
            }
            auto& partPalettes=route.probe?maskedPalettes:palettes;
            auto loadTexture=[&](const std::filesystem::path& path,bool packed=false,bool fabric=false,bool inspectCoverage=false){
            const bool inspectHighlight=sekaiHighlight&&path==part.texture;
            auto& texture=(inspectHighlight?eyeHighlightTextures:packed?hairTextures:inspectCoverage?clippedTextures:fabric?fabricTextures:textures)[path];
            if(!texture){
                auto size=std::filesystem::file_size(path);
                if(!size||size>32*1024*1024)throw std::runtime_error("Texture size");
                std::vector<unsigned char> bytes(size);
                if(!std::ifstream(path,std::ios::binary).read(reinterpret_cast<char*>(bytes.data()),size))throw std::runtime_error("Texture read failed");
                Pin data(*this,array(Class("System","Byte"),bytes));
                Pin tex(*this,require(objectNew_(klass("Texture2D")),"Texture2D"));
                int dim=2;void* dims[]{&dim,&dim};Call(Method(objectClass_(tex.Get()),".ctor",2,false,{8,8}),tex.Get(),dims);track(tex.Get());
                bool dynamic=packed&&reflectionGain>0&&!gpuHair&&!driver.hair.texture;
                bool faceEdge=headFit.applied()&&headFit.texture==path;
                bool blendNeck=(faceEdge||(seamFit.applied()&&seamFit.texture==path))&&!packed;
                bool inspectSkin=!packed&&(mixedSkin.contains(path)||blendNeck);
                void* args[]{tex.Get(),data.Get(),(packed||pmx||inspectCoverage||fabric||inspectSkin||inspectHighlight)?&no:&yes};
                auto ok=require(Call(load,nullptr,args),"Texture decode");
                if(!*static_cast<bool*>(unbox_(ok)))throw std::runtime_error("Invalid texture");
                auto readPmxPalette=[&]{
                    if(!pmx||partPalettes.count(path))return;
                    auto& palette=partPalettes[path];
                    int w=Int(tex.Get(),"get_width"),h=Int(tex.Get(),"get_height");
                    if(w>0&&h>0&&int64_t(w)*h<=4096*4096&&paletteBudget){
                        int step=std::max(1,(std::max(w,h)+1023)/1024);
                        int nx=(w+step-1)/step,ny=(h+step-1)/step;
                        if(size_t(nx)*ny<=paletteBudget){
                            Pin raw(*this,invoke(tex.Get(),"GetPixels32"));
                            if(raw.Get()&&arrayLength_(raw.Get())==uintptr_t(w)*h){
                                auto src=reinterpret_cast<const unsigned char*>(arrayData(raw.Get()));
                                palette.w=nx;palette.h=ny;palette.pixels.resize(size_t(nx)*ny);
                                for(int y=0;y<ny;y++)for(int x=0;x<nx;x++){
                                    // Average RGB independently of alpha. Campus uses alpha as
                                    // control data on hair, not as a premultiplication factor.
                                    int x0=x*w/nx,x1=(x+1)*w/nx,y0=y*h/ny,y1=(y+1)*h/ny;
                                    int sum[4]{},area=(x1-x0)*(y1-y0);
                                    for(int sy=y0;sy<y1;sy++)for(int sx=x0;sx<x1;sx++)
                                        for(int c=0;c<4;c++)sum[c]+=src[4*(sy*w+sx)+c];
                                    for(int c=0;c<4;c++)palette.pixels[y*nx+x][c]=static_cast<unsigned char>((sum[c]+area/2)/area);
                                }
                                paletteBudget-=palette.pixels.size();
                            }
                        }
                    }
                };
                // Preserve unmodified pigments for fabric. Masked layers need
                // gutter padding before both shadow and base are downsampled.
                if(!inspectCoverage)readPmxPalette();
                if(inspectCoverage||fabric||inspectSkin||inspectHighlight){
                    int w=Int(tex.Get(),"get_width"),h=Int(tex.Get(),"get_height");
                    if(w>0&&h>0&&int64_t(w)*h<=4096*4096){
                        Pin raw(*this,invoke(tex.Get(),"GetPixels32"));
                        if(raw.Get()&&arrayLength_(raw.Get())==uintptr_t(w)*h){
                            auto pixels=reinterpret_cast<unsigned char*>(arrayData(raw.Get()));
                            const bool nativeMask=inspectHighlight&&eyeRoute.material&&std::strcmp(eyeRoute.material,"m_ehl")==0;
                            const auto signal=nativeMask?EyeHighlight::encodeNative(pixels,size_t(w)*h):EyeHighlight::NativeMask::Unchanged;
                            const bool rgbMask=signal!=EyeHighlight::NativeMask::Unchanged;
                            const bool expanded=inspectHighlight&&!nativeMask&&EyeHighlight::expand(pixels,size_t(w)*h);
                            if(expanded||signal==EyeHighlight::NativeMask::OpaqueGray)
                                driver.report["eyeHighlightMasks"].push_back(part.authoredName);
                            if(rgbMask)driver.report["eyeHighlightRgb"].push_back(part.authoredName);
                            size_t blended=blendNeck?NeckFit::tint(faceEdge?headFit:seamFit,pixels,w,h,false):0;
                            if(blended)driver.report[faceEdge?"headFit":"neckFit"]["tintedPixels"]=blended;
                            if(inspectSkin&&mixedSkin.contains(path))for(auto* p:mixedSkin.at(path))
                                skinSamples[p]=SkinLight::sample(*p,pixels,w,h);
                            auto fitted=fabric?FitDarkFabric(pixels,size_t(w)*h):0;
                            if(fitted)driver.report["fabricTonePixels"][textureName(path)]=fitted;
                            size_t padded=0;
                            // A small cheek mark may cover less than the generic
                            // fabric mask threshold. Never draw its transparent face backing.
                            const bool makeup=path.filename()==L"acce_9_face_cutout.png"&&
                                path.parent_path().extension()==L".facewear";
                            if(inspectCoverage){
                                // Explicit clips may be mostly fractional alpha. Only
                                // inferred clips need the bimodal histogram test.
                                if(makeup||HasCoverageMask(pixels,size_t(w)*h))coverageMasks.insert(path);
                                if(route.clip||coverageMasks.contains(path))
                                    padded=PadCutoutEdges(pixels,w,h);
                                if(padded)driver.report["paddedCutoutPixels"][textureName(path)]=padded;
                            }
                            if(fitted||padded||blended||expanded||rgbMask){
                                void* upload[]{raw.Get()};invoke(tex.Get(),"SetPixels32",1,upload);
                            }
                        }
                    }
                }
                if(inspectCoverage)readPmxPalette();
                if((pmx||inspectCoverage||fabric||inspectSkin||inspectHighlight)&&!packed){void* finish[]{&yes,&yes};invoke(tex.Get(),"Apply",2,finish);}
                if(packed){
                    // Keep CGSS face/hair atlases independent. Only replace a
                    // missing (fully opaque) channel on the private hair copy.
                    auto w=Int(tex.Get(),"get_width"),h=Int(tex.Get(),"get_height");
                    if(w>0&&h>0&&int64_t(w)*h<=4096*4096){
                        Pin pixels(*this,invoke(tex.Get(),"GetPixels32"));
                        Pin type(*this,arrayNew_(klass("Color32"),0));
                        if(pixels.Get()&&type.Get()&&objectClass_(pixels.Get())==objectClass_(type.Get())&&
                           arrayLength_(pixels.Get())==uintptr_t(w)*h){
                            auto bytes32=reinterpret_cast<unsigned char*>(arrayData(pixels.Get()));
                            int j=0;while(j<w*h&&bytes32[4*j+3]==255)++j;
                            if(dynamic){
                                auto& field=driver.hair;
                                auto resource=source;
                                resource.replace_extension(".live");
                                field.load(resource,rig.profile);
                                field.prepare(rig,part,w,h);
                                field.albedo.resize(w*h);
                                std::memcpy(field.albedo.data(),bytes32,4*field.albedo.size());
                                auto head=target.at("Head").transform;
                                field.head=pin(head);field.renderer=pin(renderer);
                                field.inverse=require(On(head,"get_worldToLocalMatrix"),"Hair head");
                                if(fromType_(result_(field.inverse))!=matrixClass)throw std::runtime_error("Hair matrix type");
                                field.visible=require(On(renderer,"get_isVisible"),"Hair visibility");
                                field.main=require(Method(klass("Camera"),"get_main",0,true),"Camera.main");
                                field.write=require(On(tex.Get(),"SetPixels32",1),"Hair upload");
                                field.upload=require(On(tex.Get(),"Apply",2),"Hair mipmaps");
                                field.gain=reflectionGain;field.pixels=pin(pixels.Get());field.texture=pin(tex.Get());
                            }else if(j==w*h&&packedAlpha>=0){
                                for(int k=0;k<j;k++)bytes32[4*k+3]=static_cast<unsigned char>(packedAlpha);
                                void* upload[]{pixels.Get()};invoke(tex.Get(),"SetPixels32",1,upload);
                                driver.report["hairAlpha"][textureName(path)]=packedAlpha;
                            }
                        }
                    }
                    if(!dynamic){void* finish[]{&yes,&yes};invoke(tex.Get(),"Apply",2,finish);}
                }
                texture=tex.Get();
            }
            return texture;
            };
            auto colorByte=[](float c){return int(std::clamp(c,0.f,1.f)*255+.5f);};
            auto shadePath=part.texture;
            shadePath.replace_extension(".shade.png");
            const bool authoredShade=!pmx&&std::filesystem::is_regular_file(shadePath);
            // Fabric color correction retains its own opt-in, independent of outlines.
            const bool garment=!translucent&&!hair&&!face&&!detail&&!eyeSheet&&!reflection&&!line&&!part.neckSurface&&
                (pmx?surfaceKind==PS::Body&&finishKind==Finish::Fabric:contour);
            const bool fabric=garment&&!authoredShade&&!white&&!iris&&label.find("skin")==std::string::npos&&
                part.attachment==ExternalPart::Attachment::None;
            const bool inspectMask=(route.clip||route.probe)&&!translucent&&!hair&&!face&&!detail&&!part.neckSurface;
            auto texture=pmx&&part.texture.empty()?surfaceControl(colorByte(part.diffuse[0]),colorByte(part.diffuse[1]),colorByte(part.diffuse[2]),colorByte(part.diffuse[3])):loadTexture(part.texture,styledHair&&(packedAlpha>=0||reflectionGain>0),fabric,inspectMask);
            void* eyeMaterial=gpuEye;
            if(gpuEye&&white&&eyeBase&&eyeHigh&&property(gpuEye,"_Highlight")&&property(gpuEye,"_Influence")&&
               size_t(eyeBase->w*eyeBase->h+eyeHigh->w*eyeHigh->h)<=uploadBudget){
                auto eyeTexture=[&](const Scsp::Plane& plane){
                    Palette map{plane.w,plane.h,{}};
                    map.pixels.resize(plane.w*plane.h);
                    std::memcpy(map.pixels.data(),plane.data.data(),plane.data.size());
                    return uploadMap(map,[](Texel v){return v;},true);
                };
                auto base=eyeTexture(*eyeBase),high=eyeTexture(*eyeHigh);
                if(base&&high){
                    Pin copy(*this,require(objectNew_(materialType),"SCSP eye"));
                    void* args[]{gpuEye};Call(materialCtor,copy.Get(),args);track(copy.Get());
                    eyeMaterial=copy.Get();
                    float unlit=0; // The source alpha was already split by light influence.
                    apply(eyeMaterial,"_Highlight",high);
                    apply(eyeMaterial,"_Influence",&unlit,true);
                    texture=base;
                    driver.report["sourceEyes"].push_back(label);
                }
            }
            if(mixed)uploadLighting();
            if(sourceSkin){
#include "NativePmxMesh.inl"
            }else{
                set(renderer,"set_sharedMesh",mesh.Get());
                set(renderer,"set_bones",localSkin?drawBones.Get():boneArray.Get());
                set(renderer,"set_rootBone",stand?parent:target.at("Hips").transform);
            }
            void* update[]{&yes};invoke(renderer,"set_updateWhenOffscreen",1,update);
            Pin verify(*this,invoke(renderer,"get_bones"));
            if(!verify.Get()||arrayLength_(verify.Get())!=(sourceSkin?1:drawBoneCount)||invoke(renderer,"get_sharedMesh")!=mesh.Get())
                throw std::runtime_error("Skinned renderer readback failed");
            if(!holdBones.empty()&&!sourceSkin){
                // get_bones returns a separate array. Never mutate the live
                // palette or the order of the compact per-draw bind poses.
                Pin frozen(*this,invoke(renderer,"get_bones"));
                if(!frozen.Get()||arrayLength_(frozen.Get())!=drawBoneCount)
                    throw std::runtime_error("Missing pause palette");
                bool changed=false;
                for(int j=0;j<int(drawBoneCount);++j){
                    auto i=holdBones.find(localSkin?drawPalette.source.at(j):size_t(j));
                    if(i==holdBones.end())continue;
                    void* a[]{i->second,&j};Call(setter,frozen.Get(),a);
                    changed=true;
                }
                if(changed)hold.draws.push_back({pin(renderer),pin(verify.Get()),pin(frozen.Get())});
            }
            if(localSkin){
                Pin checkBinds(*this,invoke(mesh.Get(),"get_bindposes"));
                if(!checkBinds.Get()||arrayLength_(checkBinds.Get())!=drawBoneCount)
                    throw std::runtime_error("Local bind count mismatch");
                for(size_t j=0;j<drawBoneCount;++j)
                    if(reinterpret_cast<void**>(arrayData(verify.Get()))[j]!=plan.bones.at(drawPalette.source[j]).transform)
                        throw std::runtime_error("Local bone order mismatch");
                const int drawId=Int(renderer,"GetInstanceID");
                if(!driver.renderPalettes.emplace(drawId,std::move(drawPalette)).second)
                    throw std::runtime_error("Repeated renderer in bone palette");
            }
            void* shade=texture;
            if(authoredShade){
                shade=loadTexture(shadePath);
                driver.report["shadeMaps"].push_back(textureName(shadePath));
            }
            Pin material(*this,require(objectNew_(materialType),"Material"));
            const char* kind=eyeTemplate?"m_eye":face&&templates.count("m_fce")?"m_fce":detail&&templates.count("m_hirco")?"m_hirco":hair&&templates.count("m_hir")?"m_hir":"m_bdy";
            if(pmx){
                auto wanted=pmx_model::nativeMaterial(surfaceKind);
                kind=templates.count(wanted)?wanted:"m_bdy";
            }
            // Native brow and lash slots 0/3 use fcp. The ebs slot is behind the iris.
            if((brow||lash)&&templates.count("m_fcp"))kind="m_fcp";
            if(eyeRoute.material)kind=eyeRoute.material;
            const bool cutout=inspectMask&&std::strcmp(kind,"m_bdy")==0&&
                route.cutout(coverageMasks.contains(part.texture));
            // Enabling a keyword on opaque m_bdy can read back true while
            // the draw still writes colour/depth for transparent texels.
            // Clone the native cutout variant, keeping the body renderer,
            // live tint and clothing ramp even on casts without m_bdyco.
            const char* materialKind=kind;
            if(cutout){
                if(templates.count("m_bdyco"))materialKind="m_bdyco";
                else if(templates.count("m_hirco"))materialKind="m_hirco";
            }
            void* matArgs[]{litDress?dressTemplate:translucent&&gpuEye?gpuEye:templates.at(materialKind)};Call(materialCtor,material.Get(),matArgs);track(material.Get());
            if(cutout&&std::strcmp(materialKind,kind)!=0){
                auto getMap=Method(materialType,"GetTexture",1,false,{0x0e});
                if(getMap)for(auto key:{"_RampMap","_RampAddMap"}){
                    if(!property(templates.at(kind),key))continue;
                    Pin name(*this,NewManagedString(key));void* args[]{name.Get()};
                    if(auto map=Call(getMap,templates.at(kind),args))apply(material.Get(),key,map);
                }
            }else if(cutout){
                // Some carriers have neither cutout slot. Match Campus
                // type 1, including the two-sided variant and depth order.
                float type=1.f,cull=0.f;
                apply(material.Get(),"_ShaderType",&type,true);
                apply(material.Get(),"_Cull",&cull,true);
                int queue=2450;void* order[]{&queue};
                invoke(material.Get(),"set_renderQueue",1,order);
                for(auto key:{"_CULL_OFF","_DEFMAP_ON"}){
                    Pin name(*this,NewManagedString(key));void* args[]{name.Get()};
                    auto method=std::strcmp(key,"_CULL_OFF")==0?"EnableKeyword":"DisableKeyword";
                    Call(Method(materialType,method,1,false,{0x0e}),material.Get(),args);
                }
            }
            apply(material.Get(),"_BaseMap",texture);
            // Opaque templates cannot reproduce a translucent overlay by
            // simply writing it into the depth buffer. Keep the base mesh.
            const bool overlay=pmx&&pmx_model::translucentOverlay(part,rig);
            // SCSP exported the entire mouth as M_Face in older bundles.
            // Keep the original template and alpha clip on the lip ink.
            const bool mouth=oral||(rig.profile=="SCSP"&&(label=="mouthline"||label=="m_face"))||
                             (pmx&&pmx_model::oralDetail(part));
            const bool faceLine=sekaiLighting&&label=="face"&&!faceSkin&&!sekaiEye&&
                EyeHighlight::faceLine(part.authoredName);
            const auto shadowSurface=translucent||eyeSheet||line||faceLine||reflection||overlay?ShadowSurface::Overlay:
                mouth?ShadowSurface::Mouth:pmx&&detail?ShadowSurface::Overlay:
                faceSkin?ShadowSurface::Face:ShadowSurface::Solid;
            const auto faceMap=sourceFaces.find(&part);
            auto [castMode,receive]=SurfaceShadow(shadowSurface,castShadows,twoSided&&!detail,
                                                  entry.value("faceReceiveShadows",true));
            if(overlay){
                invoke(child.Get(),"SetActive",1,off);
                driver.report["skippedTranslucentOverlays"].push_back(part.authoredName);
            }
            if(sekaiEye||(pmx&&eyeSheet&&!pmxWhite)){
                float always=8.f;
                apply(material.Get(),"_StencilComp",&always,true);
            }
            if(sekaiEye){
                // Face has no separate m_ebs/sclera stencil writer. Respect
                // the carrier's eye and highlight order without writing depth.
                float keep=0.f;
                apply(material.Get(),"_StencilPass",&keep,true);
                int queue=eyeRoute.queue;
                void* args[]{&queue};invoke(material.Get(),"set_renderQueue",1,args);
            }
            if(pmx&&(eyeSheet||detail)){
                int queue=surfaceKind==PS::White?2001:iris?2002:2003;
                void* args[]{&queue};invoke(material.Get(),"set_renderQueue",1,args);
            }
            if(liveFace&&((!pmx&&(white||iris||reflection))||
                         (pmx&&pmxWhite&&(white||iris||surfaceKind==PS::Glint)))){
                float ref=68,mask=108,pass=white?2.f:0.f,comp=white?8.f:3.f;
                apply(material.Get(),"_StencilRef",&ref,true);
                apply(material.Get(),"_StencilReadMask",&mask,true);
                apply(material.Get(),"_StencilWriteMask",&mask,true);
                apply(material.Get(),"_StencilComp",&comp,true);
                apply(material.Get(),"_StencilPass",&pass,true);
                int queue=white?2001:iris?2002:2003;
                void* args[]{&queue};invoke(material.Get(),"set_renderQueue",1,args);
                driver.report["gaze"]["maskPasses"].push_back(label);
            }
            void* definitionMap=part.neckSurface?neckControl:styledHair?hairControl:oralLight?oralControl:styledFace?faceControl:neutral.Get();
            bool skinField=false;
            if(fitNeck&&part.neckSurface&&mixed)
                definitionMap=neutral.Get();
            if(sourceField){
                definitionMap=sourceField;
                skinField=shadeMap!=nullptr||fill.filled!=0;
            }else if(!pmx&&!skinBand.coverage.empty()){
                const int side=sampledFace?SkinLight::neckFieldSide(part,seamCorners,uploadBudget):256;
                auto mask=SkinLight::field(part,skinBand.coverage,side,nullptr,nullptr,handLight!=0);
                auto neck=SkinLight::field(part,skinBand.neck,side,seamCorners);
                if(!mask.empty()){
                    Palette map{side,side,{}};
                    map.pixels.reserve(mask.size());
                    for(size_t i=0;i<mask.size();++i)
                        map.pixels.push_back(SkinLight::definition(127.5f*(neck.empty()?1:1-neckStrength*neck[i]),
                                                                  skinGreen*mask[i]));
                    if(auto field=uploadMap(map,[](Texel v){return v;},seamCorners!=nullptr)){
                        definitionMap=field;skinField=true;
                        if(part.neckSurface||seamCorners)driver.report["throatField"]=map.w;
                    }
                }
            }
            if(faceMap!=sourceFaces.end()){
                definitionMap=faceMap->second;
            }else if(jawMatches){
                int side=jawContour.span?(sekaiLighting&&uploadBudget>=1024*1024?1024:512):256;
                auto mask=SkinLight::field(part,underside,side,seamCorners,&jawContour);
                if(!mask.empty()){
                    Palette map{side,side,{}};
                    map.pixels.reserve(mask.size());
                    float strength=tuning.value("jawDefStrength",1.f);
                    for(float w:mask)map.pixels.push_back(SkinLight::definition(faceResponse*(1-strength*w),128));
                    if(auto field=uploadMap(map,[](Texel v){return v;},seamCorners!=nullptr)){
                        definitionMap=field;
                        driver.report["jawField"]={{"base",faceResponse},{"floor",faceResponse*(1-strength)},{"size",map.w}};
                        if(jawContour.span)driver.report["jawContour"]={{"tip",jawContour.tip},
                            {"span",jawContour.span},{"reference",jawContour.reference},{"center",jawContour.boundary(0)[0]}};
                    }
                }
            }else if(central&&legacyFace&&rig.profile=="SCSP"&&!entry.contains("faceDefRed")&&entry.value("fitJawField",true)){
                auto mask=ChinField(part);
                if(!mask.empty()){
                    Palette map{128,128,{}};
                    float gain=std::min(20,255-faceResponse)*tuning.value("jawDefStrength",1.f);
                    for(float weight:mask)map.pixels.push_back(SkinLight::definition(faceResponse+gain*weight,128));
                    if(auto field=uploadMap(map,[](Texel v){return v;})){
                        definitionMap=field;
                        driver.report["jawField"]={{"base",faceResponse},{"peak",faceResponse+gain},{"size",map.w}};
                    }
                }
            }
            const bool isolateRamp=!pmx&&SurfaceFit::isolateCostumeRamp(kind,translucent);
            if(isolateRamp){
                Pin keyword(*this,NewManagedString("_RAMPADD_ON"));void* args[]{keyword.Get()};
                Call(Method(materialType,"DisableKeyword",1,false,{0x0e}),material.Get(),args);
                // Some passes retain the lookup even with the keyword off.
                if(property(material.Get(),"_RampAddMap")){
                    auto& black=controls[{0,0,0,0}];
                    if(!black)black=surfaceControl(0,0,0,0);
                    apply(material.Get(),"_RampAddMap",black);
                }
            }
            void* highlight=nullptr;
            if(pmx){
                // Only the ramp lookup is reusable. The donor's secondary
                // UV patterns refer to a different costume.
                auto control=[&](Texel c){
                    auto& t=controls[c];
                    if(!t)t=surfaceControl(c[0],c[1],c[2],c[3]);
                    return t;
                };
                apply(material.Get(),"_RampAddMap",control({0,0,0,0}));
                if(!face&&!hair){
                    auto data=pmx_model::definition(finishKind,part.pmxSpecular);
                    if(finishKind==Finish::Neck)data=pmx_model::definition(Finish::Skin);
                    if(nativeLight&&(finishKind==Finish::Skin||finishKind==Finish::Neck))
                        data[1]=static_cast<unsigned char>(skinGreen);
                    definitionMap=control(data);
                }
                // Identical response on both sides of a PMX material cut.
                if((finishKind==Finish::Skin||finishKind==Finish::Neck)&&!skinBand.neck.empty()){
                    const int side=SkinLight::neckFieldSide(part,seamCorners,uploadBudget);
                    auto mask=SkinLight::field(part,skinBand.neck,side,seamCorners);
                    if(!mask.empty()){
                        auto base=pmx_model::definition(Finish::Skin);
                        auto throatBase=pmx_model::definition(Finish::Neck);
                        Palette map{side,side,{}};
                        map.pixels.reserve(mask.size());
                        for(float w:mask)
                            map.pixels.push_back(SkinLight::definition(
                                std::lerp(float(base[0]),float(throatBase[0]),w*neckStrength),skinGreen));
                        if(auto field=uploadMap(map,[](Texel v){return v;},seamCorners!=nullptr)){
                            definitionMap=field;skinField=true;
                            if(seamCorners)driver.report["throatField"]=map.w;
                        }
                    }
                }
                auto it=partPalettes.find(part.texture);
                if(it!=partPalettes.end()&&finishKind!=Finish::Detail){
                    auto& palette=it->second;
                    auto& map=(route.probe?maskedShades:shades)[{part.texture,finishKind}];
                    if(!map)map=uploadMap(palette,[&](Texel c){return pmx_model::shadeTexel(c,finishKind);});
                    if(map)shade=map;
                    if(styledHair){
                        auto& maps=hairMaps[part.texture];
                        if(!maps.first)maps.first=uploadMap(palette,pmx_model::hairHighlight);
                        if(!maps.second)maps.second=uploadMap(palette,[&](Texel c){return pmx_model::hairDefinition(c,hairResponse,hairGloss);});
                        highlight=maps.first;
                        if(maps.second)definitionMap=maps.second;
                    }
                }
                if(part.texture.empty()&&finishKind!=Finish::Detail){
                    Texel baseColor{};
                    for(int c=0;c<4;c++)baseColor[c]=static_cast<unsigned char>(colorByte(part.diffuse[c]));
                    auto shadow=pmx_model::shadeTexel(baseColor,finishKind);
                    // The PMX diffuse coefficients are linear when untextured.
                    shade=control(shadow);
                    if(styledHair)highlight=control(pmx_model::hairHighlight(baseColor));
                }
                driver.report["pmxSurfaces"].push_back({{"mesh",part.authoredName},{"finish",int(finishKind)},
                    {"shade",shade!=texture},{"hairHighlight",highlight!=nullptr},{"template",materialKind}});
            }
            const bool nativeHighlight=sekaiHighlight&&std::strcmp(kind,"m_ehl")==0;
            bool eyeRampBound=false;
            const bool faceEye=EyeHighlight::followFace(rig.profile,materialKind,eyeSheet,eyeLayer,receive);
            if(faceEye){
                // Campus takes min(directional, visibility). Zero the shadow
                // strength on this clone only, leaving the camera light live.
                Pin strength(*this,NewManagedString("_ActorShadowParams"));
                float noShadow[4]{};
                void* values[]{strength.Get(),noShadow};
                Call(require(Method(materialType,"SetVector",2,false,{0x0e,0x11}),"Eye shadow strength"),material.Get(),values);
                if(faceControl)definitionMap=faceControl;
                if(templates.contains("m_fce")&&property(templates.at("m_fce"),"_RampMap")&&property(material.Get(),"_RampMap")){
                    Pin key(*this,NewManagedString("_RampMap"));void* args[]{key.Get()};
                    auto getMap=Method(materialType,"GetTexture",1,false,{0x0e});
                    if(getMap)if(auto ramp=Call(getMap,templates.at("m_fce"),args)){
                        apply(material.Get(),"_RampMap",ramp);
                        eyeRampBound=Call(getMap,material.Get(),args)==ramp;
                    }
                }
            }else if(EyeHighlight::useLitRamp(materialKind,eyeSheet,eyeLayer,receive)&&property(material.Get(),"_RampMap")){
                // The same lookup controls directional and cast shadow tint
                // in both Forward and GBuffer. Keep the original eye pass,
                // depth, reflection, source alpha and animated tint intact.
                constexpr auto texel=EyeHighlight::litRamp;
                auto& ramp=controls[texel];
                if(!ramp)ramp=surfaceControl(texel[0],texel[1],texel[2],texel[3]);
                apply(material.Get(),"_RampMap",ramp);
                Pin key(*this,NewManagedString("_RampMap"));void* args[]{key.Get()};
                auto getMap=Method(materialType,"GetTexture",1,false,{0x0e});
                eyeRampBound=getMap&&Call(getMap,material.Get(),args)==ramp;
            }
            apply(material.Get(),"_ShadeMap",nativeHighlight?nullptr:shade);
            if(face&&!eyeTemplate){
                driver.report["faceTemplate"]=kind;
                Pin kw(*this,NewManagedString("_LAYERMAP_ON"));void* clear[]{kw.Get()};
                Call(Method(materialType,"DisableKeyword",1,false,{0x0e}),material.Get(),clear);
            }
            apply(material.Get(),"_DefMap",nativeHighlight?nullptr:definitionMap);
            for(auto prop:{"_EmissionMap","_LayerMap","_HighlightMap","_AnisotropicMap"})apply(material.Get(),prop,nullptr);
            // Use only the imported hair colour as the highlight hue.
            if(styledHair&&!(gpuHair&&ring&&!hairGloss))apply(material.Get(),"_HighlightMap",pmx?(highlight?highlight:controls.at({0,0,0,0})):(packedAlpha>=0?loadTexture(part.texture):texture));
            float zero=0,one=1;
            float back=2.f;
            if(eyeView.valid){
                apply(material.Get(),"_Cull",&back,true);
                Pin code(*this,NewManagedString("_CULL_OFF"));void* args[]{code.Get()};
                Call(Method(materialType,"DisableKeyword",1,false,{0x0e}),material.Get(),args);
                driver.report["viewEyeLayers"].push_back({{"index",partIndex},{"mesh",label},{"flipped",eyeView.flipped}});
            }else if(!sekaiEye)apply(material.Get(),"_Cull",opaqueFabric||(contour&&part.neckSurface)||
                ((central||sourceFaces.contains(&part))&&entry.value("faceBackCull",!sekaiLighting))?&back:&zero,true);
            apply(material.Get(),"_ZWrite",translucent||sekaiEye?&zero:&one,true);
            apply(material.Get(),"_ReceiveShadows",receive?&one:&zero,true);
            // Inherit the current camera's main light, ramp bias and shadow
            // atlas. Never pin global lighting vectors on a face material.
            if(!receive&&!translucent){
                Pin keyword(*this,NewManagedString("_ACTOR_SHADOWS_OFF"));void* args[]{keyword.Get()};
                Call(Method(materialType,"EnableKeyword",1,false,{0x0e}),material.Get(),args);
            }
            apply(material.Get(),"_EnableLayerMap",&zero,true);
            if(detail||line||(pmx&&eyeSheet)||cutout||eyeRoute.clip){
                Pin keyword(*this,NewManagedString("_ALPHATEST_ON"));void* args[]{keyword.Get()};
                Call(Method(materialType,"EnableKeyword",1,false,{0x0e}),material.Get(),args);
                apply(material.Get(),"_AlphaClip",&one,true);
                if(cutout){
                    float cutoff=surface?surface->cutoff:.32f;
                    apply(material.Get(),"_Cutoff",&cutoff,true);
                    if(surface){
                        float cull=float(surface->cull),depth=float(surface->zwrite);
                        apply(material.Get(),"_Cull",&cull,true);
                        apply(material.Get(),"_ZWrite",&depth,true);
                        // Keep cutouts in Campus' depth-writing cutout range,
                        // even if the source game sorted them as transparent.
                        int queue=surface->queue>=2450&&surface->queue<=2500?surface->queue:2450;
                        set(material.Get(),"set_renderQueue",&queue);
                    }
                    auto state=Call(require(Method(materialType,"IsKeywordEnabled",1,false,{0x0e}),"keyword readback"),material.Get(),args);
                    driver.report["coverageMasks"][label]=state&&*static_cast<bool*>(unbox_(state));
                    driver.report["cutoutPass"][label]={{"template",materialKind},{"queue",Int(material.Get(),"get_renderQueue")},{"cutoff",cutoff}};
                }
            }
            if(translucent){
                int queue=3000;
                if(litDress){
                    auto key=dressKey(part);
                    const auto states=entry.find("scspDressState");
                    auto value=[&](const char* name,float fallback,float limit=1.f){
                        if(states!=entry.end()&&states->contains(key)){
                            auto& state=states->at(key);
                            if(state.contains(name)&&state.at(name).is_number()){
                                float v=state.at(name).get<float>();
                                if(v>=0&&v<=limit)return v;
                            }
                        }
                        return fallback;
                    };
                    auto q=value("queue",3000,3999);
                    if(q>=3000)queue=int(q);
                    float depth=value("_ZWrite",1),cull=value("_Cull",0,2);
                    float shade=value("_ShadeEffect",.3f),edge=value("_ShadowEdgeSmoothness",.05f);
                    float influence=value("_LightInfluence",1),alpha=value("_AlphaGain",1);
                    if(surface){
                        depth=float(surface->zwrite);cull=float(surface->cull);alpha=surface->alpha;
                        if(surface->queue>=3000&&surface->queue<4000)queue=surface->queue;
                    }
                    apply(material.Get(),"_MainTex",texture);
                    apply(material.Get(),"_ZWrite",&depth,true);
                    apply(material.Get(),"_Cull",&cull,true);
                    apply(material.Get(),"_ShadeEffect",&shade,true);
                    apply(material.Get(),"_ShadowEdgeSmoothness",&edge,true);
                    apply(material.Get(),"_LightInfluence",&influence,true);
                    apply(material.Get(),"_AlphaGain",&alpha,true);
                    bool spec=specMap&&sourceField&&!shadeMap;
                    if(spec){
                        apply(material.Get(),"_SpecField",sourceField);
                        apply(material.Get(),"_HasSpec",&one,true);
                    }
                    driver.report["dressState"][key]={{"zWrite",depth},{"cull",cull},{"spec",spec},{"queue",queue}};
                }else if(gpuEye){
                    float always=8.f;
                    apply(material.Get(),"_Atlas",&zero,true);
                    apply(material.Get(),"_Test",&always,true);
                    apply(material.Get(),"_Influence",&zero,true);
                    apply(material.Get(),"_Highlight",texture);
                }else{
                    set(material.Get(),"set_shader",alphaShader);
                    apply(material.Get(),"_MainTex",texture);
                }
                set(material.Get(),"set_renderQueue",&queue);
                materialKind="alphaBlend";
                auto shader=invoke(material.Get(),"get_shader");
                driver.report["alphaBlend"][label]={{"shader",Text(shader,"get_name")},{"queue",Int(material.Get(),"get_renderQueue")}};
            }
            set(renderer,"set_sharedMaterial",material.Get());
            bool eyePass=gpuEye&&(iris||(label.starts_with("eyesclera_")&&part.texture.stem().string().ends_with("_eye_composite")));
            if(eyePass&&eyeView.valid&&liveFace&&!pmx){
                // The extra glint pass is double-sided. Only shade pixels
                // whose native eye pass wrote the sclera stencil in this view.
                float equal=3.f;
                apply(eyeMaterial,"_Test",&equal,true);
            }
            void* secondPass=eyePass?eyeMaterial:styledHair?gpuHair:nullptr;
            if(blendInk&&shell){
                // A transparent garment uses the same skinned mesh for both
                // draws. Sample the base alpha again, never draw a solid quad.
                Pin ink(*this,require(objectNew_(materialType),"Dress outline"));
                void* copy[]{material.Get()};Call(materialCtor,ink.Get(),copy);track(ink.Get());
                float front=1.f,scale=std::min(sourceInk->width,.003f)/12.f;
                apply(ink.Get(),"_InkScale",&scale,true);
                apply(ink.Get(),"_Cull",&front,true);
                apply(ink.Get(),"_ZWrite",&zero,true);
                Pin name(*this,NewManagedString("_InkColor"));
                auto color=sourceInk->color;
                void* tint[]{name.Get(),color.data()};
                Call(require(Method(materialType,"SetVector",2,false,{0x0e,0x11}),"Dress ink color"),ink.Get(),tint);
                secondPass=ink.Get();
                driver.report["dressInk"][dressKey(part)]=scale;
            }
            if(secondPass){
                if(styledHair&&rig.profile=="SCSP"){
                    const auto& mapped=reflectionUV();
                    if(mapped.size()!=part.vertices.size())throw std::runtime_error("Hair UV count mismatch");
                    Pin uv2(*this,packedArray(klass("Vector2"),mapped));
                    set(mesh.Get(),"set_uv2",uv2.Get());
                }
                // One submesh, two passes. Only the native pass casts shadows.
                Pin passes(*this,require(arrayNew_(materialType,2),"Surface materials"));
                for(int index=0;index<2;++index){
                    void* item=index?secondPass:material.Get();
                    void* args[]{item,&index};Call(setter,passes.Get(),args);
                }
                set(renderer,"set_sharedMaterials",passes.Get());
                Pin result(*this,invoke(renderer,"get_sharedMaterials"));
                if(!result.Get()||arrayLength_(result.Get())!=2||
                   reinterpret_cast<void**>(arrayData(result.Get()))[1]!=secondPass)
                    throw std::runtime_error("Surface pass binding mismatch");
                auto& count=driver.report["gpuSurface"][eyePass?"eyes":blendInk?"dressInk":"hair"];
                count=count.is_null()?1:count.get<int>()+1;
            }
            if(driver.lightKey&&property(material.Get(),"_ActorIndex"))
                driver.lightMaterials.push_back(pin(material.Get()));
            auto donor=donors.at(kind);
            const bool tintDress=litDress&&property(templates.at(kind),"_MultiplyColor");
            if((tintDress||(!translucent&&(liveLighting||sekaiEye||(seamFit.applied()&&part.neckSurface))))&&entry.value("syncLiveTint",true)){
                if(!driver.tintKey){
                    driver.tintKey=pin(NewManagedString("_MultiplyColor"));
                    driver.getTint=Method(materialType,"GetColor",1,false,{0x0e});
                    driver.setTint=Method(materialType,"SetColor",2,false,{0x0e,0x11});
                    auto color=Class("UnityEngine","Color");
                    driver.tintFailed=!color||!driver.getTint||!driver.setTint||
                        fromType_(result_(driver.getTint))!=color||fromType_(param_(driver.setTint,1))!=color;
                }
                if(!driver.tintFailed){
                    auto source=faceEye&&templates.contains("m_fce")&&property(templates.at("m_fce"),"_MultiplyColor")?templates.at("m_fce"):templates.at(kind);
                    auto& groups=driver.tints;
                    auto it=std::find_if(groups.begin(),groups.end(),[&](auto& g){return handleTarget_(g.source)==source;});
                    if(it==groups.end()){
                        groups.emplace_back().source=pin(source);
                        it=groups.end()-1;
                    }
                    it->targets.push_back(pin(material.Get()));
                }
            }
            if((liveFace||swapHair)&&entry.value("syncHairFrame",true)&&
               (std::strcmp(kind,"m_hir")==0||std::strcmp(kind,"m_hirco")==0)){
                if(!driver.directionKeys[0]){
                    driver.directionKeys={pin(NewManagedString("_HeadDirection")),pin(NewManagedString("_HeadUpDirection"))};
                    driver.readDirection=Method(materialType,"GetVector",1,false,{0x0e});
                    driver.writeDirection=Method(materialType,"SetVector",2,false,{0x0e,0x11});
                    auto vec=Class("UnityEngine","Vector4");
                    driver.directionError=!vec||!driver.readDirection||!driver.writeDirection||
                        fromType_(result_(driver.readDirection))!=vec||fromType_(param_(driver.writeDirection,1))!=vec;
                }
                if(!driver.directionError){
                    auto source=templates.at(kind);
                    auto& groups=driver.hairFrames;
                    auto it=std::find_if(groups.begin(),groups.end(),[&](auto& g){return handleTarget_(g.source)==source;});
                    if(it==groups.end()){
                        groups.emplace_back().source=pin(source);
                        it=groups.end()-1;
                    }
                    it->targets.push_back(pin(material.Get()));
                }
            }
            if((liveLighting||sekaiEye)&&entry.value("syncHeadMatrix",true)&&
               (std::strcmp(kind,"m_fce")==0||std::strcmp(kind,"m_fcp")==0||
                std::strcmp(kind,"m_eye")==0||std::strcmp(kind,"m_ehl")==0||std::strcmp(kind,"m_ebs")==0)){
                if(!driver.reflectionName){
                    driver.reflectionName=pin(NewManagedString("_HeadXAxisReflectionMatrix"));
                    driver.readReflection=Method(materialType,"GetMatrix",1,false,{0x0e});
                    driver.writeReflection=Method(materialType,"SetMatrix",2,false,{0x0e,0x11});
                    auto matrix=Class("UnityEngine","Matrix4x4");
                    driver.matrixError=!matrix||!driver.readReflection||!driver.writeReflection||
                        fromType_(result_(driver.readReflection))!=matrix||
                        fromType_(param_(driver.writeReflection,1))!=matrix;
                }
                if(!driver.matrixError){
                    auto source=templates.at(kind);
                    auto& groups=driver.faceMatrices;
                    auto it=std::find_if(groups.begin(),groups.end(),[&](auto& g){return handleTarget_(g.source)==source;});
                    if(it==groups.end()){
                        groups.emplace_back().source=pin(source);
                        it=groups.end()-1;
                    }
                    it->targets.push_back(pin(material.Get()));
                }
            }
            auto getter=require(On(donor,"get_renderingLayerMask"),"Renderer.renderingLayerMask");
            // Unity Renderer.renderingLayerMask is UInt32 (IL2CPP_TYPE_U4), unlike GameObject.layer.
            if(typeCode_(result_(getter))!=0x09)throw std::runtime_error("Renderer.renderingLayerMask: expected UInt32");
            auto boxed=require(Call(getter,donor),"Renderer.renderingLayerMask value");
            auto mask=*static_cast<uint32_t*>(unbox_(boxed));
            set(renderer,"set_renderingLayerMask",&mask);
            layer=Int(invoke(donor,"get_gameObject"),"get_layer");
            set(child.Get(),"set_layer",&layer);
            set(renderer,"set_shadowCastingMode",&castMode);
            set(renderer,"set_receiveShadows",receive?&yes:&no);
            // The Live pass draws a shader tag independently of the Unity shadow mode.
            Pin pass(*this,NewManagedString("ShadowCaster"));
            bool enabled=castMode!=0;
            void* passArgs[]{pass.Get(),&enabled};
            invoke(material.Get(),"SetShaderPassEnabled",2,passArgs);
            auto passState=require(invoke(material.Get(),"GetShaderPassEnabled",1,passArgs),"ShadowCaster state");
            if(*static_cast<bool*>(unbox_(passState))!=enabled)throw std::runtime_error("ShadowCaster state mismatch");
            // Source opt-outs have to suppress the actual shell draws too.
            // Only change the per-renderer clone, after the final skin/fold
            // guards. Keep the base, base depth, motion and shadow passes.
            int mutedInkPasses=0;
            if(!translucent&&(inkStats.removedShell(hull.active,sides.added)||route.muteShell(cutout,sourceInk,lineMap!=nullptr,hull.active!=0))){
                bool off=false;
                for(auto tag:Outline::shellPasses){
                    Pin key(*this,NewManagedString(tag));
                    void* args[]{key.Get(),&off};
                    invoke(material.Get(),"SetShaderPassEnabled",2,args);
                    auto state=require(invoke(material.Get(),"GetShaderPassEnabled",1,args),"Outline pass state");
                    if(!*static_cast<bool*>(unbox_(state)))++mutedInkPasses;
                }
            }
            if(!driver.report.contains("passes")||!driver.report["passes"].contains(materialKind)){
                auto& names=driver.report["passes"][materialKind];names=Json::array();
                if(On(material.Get(),"get_passCount")){
                    int count=Int(material.Get(),"get_passCount");
                    for(int pi=0;pi<count&&pi<48;++pi){
                        void* indexArgs[]{&pi};
                        names.push_back(String(invoke(material.Get(),"GetPassName",1,indexArgs)));
                    }
                }
            }
            const auto layerRead=Int(child.Get(),"get_layer");
            auto checkMask=require(Call(getter,renderer),"External renderingLayerMask");
            const auto maskRead=*static_cast<uint32_t*>(unbox_(checkMask));
            if(layerRead!=layer||maskRead!=mask)throw std::runtime_error("External shadow layer mismatch");
            driver.report["shadowParts"].push_back({{"mesh",pmx?part.authoredName:part.meshName},{"material",materialKind},
                {"rendererId",Int(renderer,"GetInstanceID")},{"donorId",Int(donor,"GetInstanceID")},
                {"jawLightMatches",jawMatches},{"oralLight",oralLight},{"skinWrist",skinBand.wrists},{"skinElbow",skinBand.elbows},
                {"seamCorners",seamCorners?seamCorners->size():0},{"seamNormals",seamNormals},{"napeCorners",napeCorners},
                {"pmxFaceNormals",pmx&&fittedFaceNormals},{"nativeFaceNormals",fittedFaceNormals},{"scleraNormals",eyeNormals},{"eyeRampBound",eyeRampBound},{"eyeFaceLighting",faceEye},{"isolatedCostumeRamp",isolateRamp},
                {"skinThroat",skinBand.throat},{"skinHand",handLight},{"skinField",skinField},
                {"packedVertices",packing.source.size()},{"reusedIndices",reusedIndices},{"centralLight",central},{"faceFieldMatches",fieldMatches},{"removedInkTriangles",nose.empty()?0:(part.triangles.size()-nose.size())/3},
                {"jawFieldNormals",jawCount},{"jawNormals",fittedFaceNormals?jawMatches:0},{"throatNormals",0},{"joinedNeckCorners",!faceSkin?seamNormals:0},{"eyeReflection",reflection},
                {"fabricBackCull",opaqueFabric},{"reverseTriangles",sides.added},{"outlineShell",shell},{"shellWidth",hull.peak},{"shellVertices",hull.active},
                {"sourceCoverage",!surface?"legacy":route.clip?"clip":route.blend?"blend":"opaque"},
                {"inkSource",inkStats.origin},{"inkColorVertices",inkStats.ink},{"inkWidthChanges",inkStats.width},{"inkDepthVertices",inkStats.depth},
                {"inkDisabledPasses",mutedInkPasses},{"shellCoplanarDepth",coplanarDepth},
                {"shellRejected",hull.rejected},{"shellFoldSuppressed",hull.folds},
                {"sourceShade",(sourceField&&shadeMap)||sourceFaces.contains(&part)},{"sourceSpec",sourceField&&specMap},
                {"sourceLine",lineMap!=nullptr},{"sourceRim",rimMap!=nullptr},
                {"rimLevel",vc[3]>>4},{"receive",receive},{"mouthReceiver",shadowSurface==ShadowSurface::Mouth},
                {"layer",layerRead},{"renderMask",maskRead},{"requestedCastMode",castMode},
                {"hairLight",styledHair},{"faceLight",styledFace},{"outline",vc[3]},{"neckSurface",part.neckSurface},{"neckVertices",neckVertices},{"receiveProperty",property(material.Get(),"_ReceiveShadows")}});
            if(sekaiEye)driver.report["shadowParts"].back()["eyeMaterial"]=part.authoredName;
            if(grouped){
                auto& ranges=driver.report["shadowParts"].back()["sections"];
                for(auto& slice:draw.slices)ranges.push_back({{"mesh",slice.name},
                    {"firstVertex",HairDraw::firstVertex(packing.source,slice.first)}});
            }
            if(localSkin){
                auto& stats=driver.report["shadowParts"].back();
                stats["renderBones"]=drawBoneCount;
                stats["sourceBones"]=plan.bones.size();
            }
            auto& groups=driver.blockSources;
            size_t group=0;
            while(group<groups.size()&&handleTarget_(groups[group].source)!=donor)++group;
            if(group==groups.size()){
                Pin block(*this,require(objectNew_(klass("MaterialPropertyBlock")),"MaterialPropertyBlock"));
                invoke(block.Get(),".ctor");
                groups.push_back({pin(donor),pin(block.Get())});
                driver.blockEmpty=On(block.Get(),"get_isEmpty");
                driver.hasBlock=On(renderer,"HasPropertyBlock");
            }
            driver.shading.push_back({groups[group].source,pin(renderer),group});
            driver.getBlock=require(On(donor,"GetPropertyBlock",1),"GetPropertyBlock");
            driver.setBlock=require(On(renderer,"SetPropertyBlock",1),"SetPropertyBlock");
            driver.report["renderMask"]=mask;
        }
        // VL obtains shadow bounds via a component, not the SkinnedMeshRenderer
        // hierarchy. Keep a private group with the same lifetime as the FBX.
        auto& stats=driver.report["shadowGroup"];
        auto groupClass=Class("VL","VLActorShadowGroup");
        auto field=groupClass?FindField(groupClass,"_renderers"):nullptr;
        if(field&&fieldFlags_&&!(fieldFlags_(field)&0x30)&&fieldValue_&&setRigReference_){
            Pin type(*this,require(typeObject_(classType_(groupClass)),"shadow group type"));
            void* query[]{type.Get(),&yes};
            Pin groups(*this,Call(Method(objectClass_(actor),"GetComponentsInChildren",2,false,{0x12,2}),actor,query));
            const auto count=groups.Get()?arrayLength_(groups.Get()):0;
            auto ft=fieldType_(field);
            auto collection=fromType_(ft);
            auto signature=TypeName(ft);
            stats={{"existing",count},{"type",signature},{"bound",0}};
            Pin items(*this,Call(Method(goType,"GetComponentsInChildren",2,false,{0x12,2}),root.Get(),renderArgs));
            // Resolve System.Type explicitly in case of overloaded methods.
            auto size=items.Get()?arrayLength_(items.Get()):0;
            if(castShadows&&size&&size==driver.shading.size()&&collection){
                void* value=nullptr;
                if(collection==objectClass_(items.Get()))value=items.Get();
                else if(signature=="System.Collections.Generic.List<UnityEngine.Renderer>"||
                        signature=="System.Collections.Generic.List`1<UnityEngine.Renderer>"){
                    value=require(objectNew_(collection),"Shadow renderer list");
                }
                if(value){
                    Pin renderers(*this,value);
                    if(value!=items.Get()){
                        invoke(value,".ctor");
                        auto list=reinterpret_cast<void**>(arrayData(items.Get()));
                        for(uintptr_t i=0;i<size;++i){void* arg[]{list[i]};invoke(value,"Add",1,arg);}
                    }
                    // Do not edit shared stage groups or the native donor's component.
                    auto group=require(Call(Method(goType,"AddComponent",1,false,{0x12}),root.Get(),query),"VLActorShadowGroup");
                    setRigReference_(group,field,renderers.Get());
                    if(fieldValue_(field,group)!=renderers.Get())throw std::runtime_error("Shadow group readback failed");
                    stats["bound"]=size;
                }
            }
        }
        if(rig.profile=="SCSP")BindVertexStreams(driver);
        void* on[]{&yes};
        if(wearMask){
            const auto wearer=Identify(actor);
            wearing_[instance]={wearer.scene,wearer.unique};
            driver.report["wearMask"]=wearMask;
            if(!outfitBodies.empty()){
                auto& borrowed=hiddenOutfitBodies_[instance];
                borrowed.reserve(outfitBodies.size());
                for(auto renderer:outfitBodies){
                    borrowed.push_back(require(newHandle_(renderer,false),"Native body handle"));
                    invoke(renderer,"set_enabled",1,off);
                    if(Bool(renderer,"get_enabled"))throw std::runtime_error("Native body still visible");
                }
                driver.report["nativeRenderersHidden"]=borrowed.size();
                if(outfit)driver.report["nativeBodiesHidden"]=borrowed.size()-headCount;
                driver.report["nativeHeadPreserved"]=!swapFace&&!swapHair;
            }
            invoke(root.Get(),"SetActive",1,on);
            notice=(swapFace||swapHair)?"已应用拼装造型":outfit?"已保留原生头部并应用外部身体和服饰":"原生人物已佩戴外部配饰";
            return;
        }
        for(uintptr_t j=0;j<n;++j)if(old[j])invoke(old[j],"set_enabled",1,off);
        invoke(root.Get(),"SetActive",1,on);
        auto label=entry.value("name",id);
        Pin name(*this,NewManagedString(("External_"+label+"_"+std::to_string(instance)).c_str()));
        void* args[]{name.Get()};invoke(GameObject(actor),"set_name",1,args);
        notice="已添加蒙皮人物 "+label+"，可在场景人物中移动或移除";
        if(!plan.panels.empty())notice+=!plan.nativeSkirt.empty()?"（原生裙摆）":
            (cloth.used.empty()?"（无裙摆修正）":"（兼容裙摆）");
#else
        (void)actor;(void)instance;(void)id;throw std::runtime_error("External FBX requires integrated plugin");
#endif
    }
