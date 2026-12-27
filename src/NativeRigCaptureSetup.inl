        // Never use paths from an imported FBX or a manifest for diagnostics.
        if(id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos&&!id.empty())try{
            auto dir=manifest.parent_path()/"Audit"/id;
            if(std::filesystem::is_directory(dir)){
                auto& c=driver.capture;
                c.folder=dir/std::to_string(instance);
                if(!std::filesystem::create_directory(c.folder))throw std::runtime_error("Existing audit");
                Json meta;
                auto vec=[&](auto& x){return reinterpret_cast<const char*>(&x);};
                std::ofstream mesh(c.folder/"mesh.bin",std::ios::binary);
                auto emit=[&](const RigPoint* pos,const RigWeight* skin,size_t count,const std::string& name,bool native,const std::vector<int>& ids){
                    meta["parts"].push_back({{"name",name},{"count",count},{"native",native}});
                    for(size_t i=0;i<count;i++){
                        RigWeight w=skin[i];
                        for(int k=0;k<4;k++)w.index[k]=w.weight[k]>0?ids.at(w.index[k]):0;
                        mesh.write(vec(pos[i]),sizeof(RigPoint));mesh.write(vec(w),sizeof(RigWeight));
                    }
                };
                std::map<std::string,int> keys;
                for(auto& [key,b]:target){
                    keys.emplace(key,int(c.transforms.size()));
                    c.transforms.push_back(pin(b.transform));
                    meta["names"].push_back(key);meta["bind"].push_back(b.bind);
                }
                std::vector<int> indices;
                if(!driver.pmx.proxies.empty()){
                    // Preserve the original carrier table exactly. The face
                    // owner's eye binds must be recorded before the proxies.
                    for(size_t i=0;i<driver.pmx.eyes.size();++i){
                        std::string name=i?"RightEye":"LeftEye";
                        if(keys.contains(name))continue;
                        keys.emplace(name,int(c.transforms.size()));
                        c.transforms.push_back(pin(eyeBones.at(i).transform));
                        meta["names"].push_back(name);
                        meta["bind"].push_back(eyeBones.at(i).bind);
                    }
                    auto& skeleton=meta["sourceSkeleton"];
                    skeleton["offset"]=c.transforms.size();
                    // One physical stream for frames.bin and mesh.bin. Keep
                    // carrier lookups separate even for shared semantic names.
                    for(size_t k=0;k<plan.targets.size();++k){
                        const auto& name=plan.targets[k];
                        const auto& bone=plan.bones.at(k);
                        indices.push_back(int(c.transforms.size()));
                        c.transforms.push_back(pin(bone.transform));
                        meta["names"].push_back("PMX/"+std::to_string(k)+"/"+name);
                        meta["bind"].push_back(bone.bind);
                        skeleton["names"].push_back(name);
                        skeleton["bind"].push_back(bone.bind);
                    }
                }else for(size_t k=0;k<plan.targets.size();++k){
                    auto& key=plan.targets[k];
                    if(!keys.count(key)){
                        keys.emplace(key,int(c.transforms.size()));
                        c.transforms.push_back(pin(plan.bones[k].transform));
                        meta["names"].push_back(key);meta["bind"].push_back(plan.bones[k].bind);
                    }
                    indices.push_back(keys.at(key));
                }
                // Preserve the two fixed Y-channel streams. Nonzero X/Z
                // deltas of the two base shapes use sparse 16-byte records.
                std::ofstream planar;
                uint32_t gripOffset=0;
                std::ofstream pads(c.folder/"grip.bin",std::ios::binary);
                std::ofstream extra(c.folder/"grip-extra.bin",std::ios::binary);
                for(auto& part:parts)if(part.skin.size()==part.vertices.size()){
                    std::vector<GripChannels::Values> delta(part.vertices.size());
                    for(auto& morph:part.morphs)for(int side=0;side<GripChannels::count;++side)
                        if(morph.name==GripChannels::names[side])
                            for(size_t v=0;v<delta.size();++v){
                                const auto& d=morph.delta.at(v);
                                delta[v][side]=d[1];
                                if(side>=2||(!d[0]&&!d[2]))continue;
                                if(!planar.is_open())planar.open(c.folder/"grip-xz.bin",std::ios::binary);
                                uint32_t index=gripOffset+uint32_t(v),channel=uint32_t(side);
                                planar.write(vec(index),4);planar.write(vec(channel),4);
                                planar.write(vec(d[0]),4);planar.write(vec(d[2]),4);
                                if(!planar)throw std::runtime_error("Grip XZ dump");
                            }
                    gripOffset+=uint32_t(delta.size());
                    for(auto& row:delta){
                        pads.write(vec(row[0]),6*sizeof(float));
                        extra.write(vec(row[6]),(row.size()-6)*sizeof(float));
                    }
                    emit(part.vertices.data(),part.skin.data(),part.skin.size(),part.meshName,false,indices);
                }
                if(planar.is_open()){
                    planar.close();if(!planar)throw std::runtime_error("Grip XZ flush");
                    meta["gripXZ"]=true;
                }
                for(uintptr_t j=0;j<n;j++){
                    if(!old[j]||!assignable_(skinType,objectClass_(old[j])))continue;
                    auto src=invoke(old[j],"get_sharedMesh");if(!src)continue;
                    auto readable=invoke(src,"get_isReadable");
                    if(!readable||!*static_cast<bool*>(unbox_(readable)))continue;
                    Pin vs(*this,invoke(src,"get_vertices")),ws(*this,invoke(src,"get_boneWeights")),bs(*this,invoke(old[j],"get_bones"));
                    if(!vs.Get()||!ws.Get()||!bs.Get()||arrayLength_(vs.Get())!=arrayLength_(ws.Get()))continue;
                    indices.clear();
                    for(uintptr_t k=0;k<arrayLength_(bs.Get());k++){
                        auto tr=reinterpret_cast<void**>(arrayData(bs.Get()))[k];
                        indices.push_back(tr&&keys.count(Text(tr,"get_name"))?keys.at(Text(tr,"get_name")):-1);
                    }
                    emit(reinterpret_cast<RigPoint*>(arrayData(vs.Get())),reinterpret_cast<RigWeight*>(arrayData(ws.Get())),
                        arrayLength_(vs.Get()),Text(src,"get_name"),true,indices);
                }
                mesh.close();if(!mesh)throw std::runtime_error("Mesh dump");
                std::ofstream info(c.folder/"rig.json");info<<meta.dump();info.close();
                c.matrix=require(On(target.at("Hips").transform,"get_localToWorldMatrix"),"Matrix");
                if(fromType_(result_(c.matrix))!=matrixClass)throw std::runtime_error("Matrix ABI");
                if(std::filesystem::exists(dir/"camera")){
                    auto type=klass("Camera");
                    c.worldToCamera=Method(type,"get_worldToCameraMatrix",0,false);
                    c.projection=Method(type,"get_projectionMatrix",0,false);
                    if(c.worldToCamera&&c.projection&&fromType_(result_(c.worldToCamera))==matrixClass&&
                       fromType_(result_(c.projection))==matrixClass)c.mainCamera=Method(type,"get_main",0,true);
                }
                c.frame=require(Method(klass("Time"),"get_frameCount",0,true),"Clock");
            }
        }catch(const std::exception& e){driver.report["captureError"]=e.what();Trace((std::string("Rig capture unavailable: ")+e.what()).c_str());}
