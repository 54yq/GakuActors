// Finalize render streams after fabric, outline and lighting adjustments.
// The source part and its collision/morph authoring arrays stay full-size.
            RenderPacking packing;
            auto packedArray=[&](auto type,const auto& values){
                return packing.source.empty()?array(type,values):array(type,packing.gather(values));
            };
            size_t reusedIndices=0;
            // Landmarks keep their source IDs through a mesh-local lookup.
            // Keep filtered triangle lists, independently driven patches and
            // generated brow shapes out of this additional compaction.
            const bool landmarks=face||detail||handLight||!nose.empty()||
                label.starts_with("bodyskin")||label=="body_hand"||part.neckSurface;
            const bool staticLayout=(!panel||panel->links.empty())&&!browMixes.contains(partIndex);
            const bool fixedUV=!(planeGaze&&(label=="eyes"||label.starts_with("eyesclera_")));
            if(rig.profile=="SCSP"&&!mixed&&!reflection&&!iris&&!white&&fixedUV&&
               (!(face||detail||handLight||!nose.empty())||staticLayout)&&
               part.vertices.size()>=256){
                auto indices=nose.empty()?part.triangles:nose;
                const auto* second=gpuHair&&styledHair?&reflectionUV():nullptr;
                const auto& directions=adjusted.empty()?part.normals:adjusted;
                const std::vector<DrawCorners::Tangent> none;
                reusedIndices=DrawCorners::reuse(indices,part,directions,nape.empty()?part.skin:nape,
                    colors,shell?hull.tangents:none,second,panel,rimKeys);
                if(reusedIndices){
                    if(nose.empty()&&(!landmarks||(staticLayout&&part.vertices.size()<=250000))&&
                       !browMixes.contains(partIndex)&&On(mesh.Get(),"Clear",1)&&
                       packing.build(part.triangles,indices,part.vertices.size())){
                        bool layout=false;void* clearArgs[]{&layout};
                        invoke(mesh.Get(),"Clear",1,clearArgs);
                        if(part.vertices.size()>65535&&packing.source.size()<=65535){
                            int fmt=0;void* args[]{&fmt};invoke(mesh.Get(),"set_indexFormat",1,args);
                        }
                        auto upload=[&](const char* type,const char* setter,const auto& values,void** handle){
                            Pin data(*this,packedArray(klass(type),values));
                            set(mesh.Get(),setter,data.Get());
                            if(handle&&*handle){
                                // Replace only this driver's private array handle.
                                auto it=std::find(driver.pins.begin(),driver.pins.end(),*handle);
                                if(it==driver.pins.end())throw std::runtime_error("Unknown mesh buffer");
                                auto next=require(newHandle_(data.Get(),false),"Packed mesh buffer");
                                freeHandle_(*handle);*it=next;*handle=next;
                            }
                        };
                        if(panel&&panel->mesh)packing.remap(*panel);
                        upload("Vector3","set_vertices",part.vertices,panel?&panel->buffer:nullptr);
                        upload("Vector2","set_uv",part.uv,nullptr);
                        upload("Vector3","set_normals",directions,panel?&panel->normalBuffer:nullptr);
                        if(shell)upload("Vector4","set_tangents",hull.tangents,panel?&panel->tangentBuffer:nullptr);
                        void** colorHandle=nullptr;
                        if(!rimKeys.empty()){
                            auto& stream=driver.rim.parts.back();
                            packing.remap(stream.vertices);stream.count=packing.source.size();
                            colorHandle=&stream.buffer;
                        }
                        upload("Color32","set_colors32",colors,colorHandle);
                        if(Int(mesh.Get(),"get_vertexCount")!=int(packing.source.size()))
                            throw std::runtime_error("Packed vertex count mismatch");
                        if(landmarks){
                            auto key=Int(mesh.Get(),"GetInstanceID");
                            if(!key||!driver.renderLandmarks.emplace(key,RenderLandmarks{
                                packing.source.size(),std::move(packing.packed)}).second)
                                throw std::runtime_error("Duplicate SCSP landmark mesh");
                        }
                    }
                    Pin indexed(*this,array(Class("System","Int32"),packing.source.empty()?indices:packing.draw));
                    set(mesh.Get(),"set_triangles",indexed.Get());
                }
            }
            // Only cache the finalized layout, after any draw-index remap.
            if(rig.profile=="SCSP"&&panel&&panel->normalBuffer)panel->cacheRenderFrames();
            if(rig.profile=="SCSP"&&panel&&panel->mesh)panel->publish.prepare(*panel);
            invoke(mesh.Get(),"RecalculateBounds");
            // Gather by the final vertex layout once, before remapping bone
            // slots. Keep every non-render consumer on the original weights.
            const auto& finalSkin=nape.empty()?part.skin:nape;
            RenderBonePalette drawPalette;
            std::vector<RigWeight> renderWeights;
            if(rig.profile=="SCSP"&&!wearMask&&part.attachment==ExternalPart::Attachment::None&&
               finalSkin.size()==part.vertices.size()){
                renderWeights=packing.source.empty()?finalSkin:packing.gather(finalSkin);
                drawPalette.compact(plan.bones.size(),renderWeights);
            }
            const bool localSkin=!drawPalette.source.empty();
            const auto drawBoneCount=localSkin?drawPalette.source.size():plan.bones.size();
            Pin drawBones(*this,localSkin?require(arrayNew_(klass("Transform"),drawBoneCount),"Local bones"):nullptr);
            Pin drawBinds(*this,localSkin?array(matrixClass,drawPalette.gather(matrices)):nullptr);
            if(localSkin){
                require(drawBinds.Get(),"Local bind handle");
                require(drawBones.Get(),"Local bone handle");
                for(int i=0;i<int(drawBoneCount);++i){
                    auto transform=plan.bones.at(drawPalette.source[i]).transform;
                    void* args[]{transform,&i};
                    Call(setter,drawBones.Get(),args);
                    if(reinterpret_cast<void**>(arrayData(drawBones.Get()))[i]!=transform)
                        throw std::runtime_error("Local transform binding mismatch");
                }
            }
            set(mesh.Get(),"set_bindposes",localSkin?drawBinds.Get():binds.Get());
            Pin weights(*this,renderWeights.empty()?packedArray(weightClass,finalSkin):array(weightClass,renderWeights));
            set(mesh.Get(),"set_boneWeights",weights.Get());
