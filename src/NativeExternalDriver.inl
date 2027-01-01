    struct ExternalFaceLink {void* handle{};int channel{},target{};float last{-1};std::string role;int alternate{-1},secondary{-1};};
#include "NativeRigCapture.inl"
#include "NativeGrip.inl"
#include "NativePmxStage.inl"
#include "NativeExternalPause.inl"
    struct ExternalDriver {
#ifdef GKMS_ACTORS_INTEGRATED
        VertexStream::Owner vertexStreams;
#endif
        ExternalHold hold;
        ExternalVisibility visibility;
        PmxStageDriver pmx;
        std::map<int,RenderBonePalette> renderPalettes;
        std::map<int,RenderLandmarks> renderLandmarks;
        struct ContactStats {
            ContactCost recent;
            uint64_t frames{},sampleNs{},hairNs{},skirtNs{},publishNs{},panelNs{},batchNs{},totalNs{};
            uint64_t reads{},changedBones{},tinyChanges{},hairStageNs{},skirtStageNs{};
            uint64_t panelSolveNs{},panelStageNs{}; // Batch work, separate from Unity-side panelNs.
        } costs;
        struct FacePreview {
            struct Map {void* texture{};void* pixels{};std::vector<unsigned char> mask;};
            FaceTuning::Target target;
            FaceTuning::Values initial,current;
            std::vector<Map> maps;
            uint64_t updates{};
        } tuning;
        struct SourcePose {
            ExternalFrame timing;
            Scsp::Pivots pivots;
            Scsp::Jacket jacket;
            std::array<void*,Scsp::Pivots::N> joints{};
            struct Link {
                void *native{},*proxy{};int joint{};bool follower{};void* swing{};
                int armSegment{-1};
                RigMatrix sample{};
                RigPoint lastPosition{};
                std::array<float,4> lastRotation{};
            };
            void *root{},*display{};
            float applied=1;
            RigMatrix lastRoot{};
            uint64_t skipped{};
            Scsp::HandContact contact;
            Scsp::HandContact::Adjustment adjustment;
            std::vector<Link> links;
            const void *world{},*rotation{},*write{};
            uint64_t updates{};
            bool failed{};
        } sourcePose;
        GripDriver grip;
        int lightSlot{-1};
        size_t lightAssignments{};
        void* lightKey{};
        const void* setLightIndex{};
        std::vector<void*> lightMaterials;
        struct Attachment {
            void* child{};
            const void* active{};
            std::filesystem::path marker;
            bool defaultVisible{},visible{};
        };
        std::vector<Attachment> attachments;
        std::chrono::steady_clock::time_point nextAttachmentCheck{};
        ExternalCloth cloth;
        ExternalStrands strands;
        ExternalPanelFit tensile;
        RigCapture capture;
        struct EyeVisibility {
            void* head{};
            const void *main{},*inverse{},*hide{};
            std::vector<void*> renderers;
            RigMatrix bind{};
            bool hidden{},failed{},useEnabled{};
        } eyeVisibility;
        struct Shading {
            void *source,*target;size_t group;bool cleared{};
            ExternalVisibility::Offscreen offscreen{};
        };
        size_t suspendedSkins{};
        uint64_t skinErrors{};
        struct BlockSource {void *source,*block;bool empty{};};
        std::vector<BlockSource> blockSources;
        const void *blockEmpty{},*hasBlock{};
        uint64_t blockReads{},blockWrites{},emptySkips{},emptyReads{},blockClears{};
        std::vector<Shading> shading;
        struct Tint {
            size_t events{};
            void* source{};
            std::vector<void*> targets;
            std::array<float,4> previous{};
            bool initialized{};
        };
        std::vector<Tint> tints;
        void* tintKey{};
        const void *getTint{},*setTint{};
        bool tintFailed{};
        size_t tintWrites{},liveChecks{},liveMismatch{},unchanged{};
        std::array<size_t,4> liveWrites{};
        bool forwardFailed{};
        // VL updates this uniform directly on its face materials, outside the
        // renderer property block. Share each read across all derived slots.
        struct FaceMatrix {
            size_t events{};
            void* source{};
            std::vector<void*> targets;
            RigMatrix previous{};
            bool initialized{};
        };
        std::vector<FaceMatrix> faceMatrices;
        const void *readReflection{},*writeReflection{};
        void* reflectionName{};
        size_t matrixWrites{};
        bool matrixError{};
        struct HairFrame {
            std::array<size_t,2> events{};
            void* source{};
            std::vector<void*> targets;
            std::array<std::array<float,4>,2> previous{};
            bool initialized{};
        };
        std::vector<HairFrame> hairFrames;
        std::array<void*,2> directionKeys{};
        const void *readDirection{},*writeDirection{};
        size_t directionWrites{};
        bool directionError{};
        const void *getBlock{},*setBlock{};
        bool shadingFailed{};
        bool liveFace{};
        LipTransition lip;
        struct DentalDrive {
            void* renderer{};
            int first{};
            ScspTeeth::Weights last{};
            bool failed{};
        } teeth;
        bool probeLips{};
        std::chrono::steady_clock::time_point lipTime{};
        std::vector<std::vector<int>> lipRows;
        size_t lipCursor{};
        std::array<void*,2> eyes{};
        struct Plane : IrisPlane{
            void *mesh{},*buffer{};
            const void* set{};
            std::array<float,4> last{};
        };
        std::vector<Plane> planes;
        SekaiFace::Look sekai;
        void* head{};
        RigMatrix faceBind{};
        std::array<RigMatrix,2> eyeBind{};
        float eyeGain{};
        bool planeError{};
        uint64_t uvWrites{};
        struct Hair : HairField {
            void *head{},*renderer{},*texture{},*pixels{};
            const void *main{},*inverse{},*write{},*upload{},*visible{};
            float gain{};
            RigPoint last{};
            bool failed{};
            uint64_t updates{};
        } hair;
        struct Surface {
            std::filesystem::path bundle,dressBundle;
            void *head{},*material{},*key{};
            const void *inverse{},*set{};
            RigPoint origin{};
            uint64_t updates{};
            bool failed{};
        } surface;
        struct Rim {
            struct Part {
                void *mesh{},*buffer{};
                const void* write{};
                size_t count{};
                std::vector<Scsp::RimVertex> vertices;
            };
            std::vector<Part> parts;
            void* head{};
            const void *position{},*main{},*view{},*projection{};
            int step{15};
            uint64_t writes{};
            bool failed{};
        } rim;
        void* face{};
        const void *read{},*write{};
        std::vector<ExternalFaceLink> links;
        struct BrowLink {
            SurfaceFit::BrowMix mix;
            void* handle{};
            int target{};
            float last{};
            bool failed{};
        };
        std::vector<BrowLink> brows;
        std::vector<void*> pins;
        Json report;
        std::map<std::string,float> peak,current;
        std::map<std::string,int> probes;
        PmxSpeech speech;
        bool failed{};
        uint64_t ticks{},writes{};
    };
    std::map<int,ExternalDriver> externalDrivers_;
    struct SurfaceBundle {void* handle{};size_t users{};};
    std::map<std::filesystem::path,SurfaceBundle> surfaceBundles_;
    RigMatrix SourceMatrix(const ExternalDriver::SourcePose& s,void* handle){
        auto node=handleTarget_(handle);
        if(!node)throw std::runtime_error("SCSP carrier");
        auto box=Call(s.world,node);
        if(!box)throw std::runtime_error("SCSP world matrix");
        RigMatrix m{};
        std::memcpy(m.data(),unbox_(box),sizeof(m));
        return m;
    }
    void TickSourcePose(ExternalDriver::SourcePose& s,int frameId=-1,GripChannels::Mix grip={}){
        if(s.links.empty()||s.failed)return;
        try{
            auto require=[](void* p,const char* why){if(!p)throw std::runtime_error(why);return p;};
            auto matrix=[&](void* handle){return SourceMatrix(s,handle);};
            Scsp::Pivots::Frame frame;
            for(int i=0;i<Scsp::Pivots::N;++i)frame[i]=matrix(s.joints[i]);
            auto offsets=s.pivots.solve(frame,grip);
            for(auto& link:s.links)
                link.sample=link.follower?matrix(link.native):frame[link.joint];
            s.adjustment=s.contact.evaluate(s.links,s.pivots,frame,offsets,grip);
            // Native FBX bones already inherit the Stage factor. Only the
            // private world-pose proxies need to mirror it, exactly once.
            const auto root=matrix(s.root);
            using P=Scsp::Pivots;
            auto body=[&](int i){return ExternalCloth::compose(frame[i],s.pivots.bind[i]);};
            const float scale=ExternalProportion::inherited(body(P::Chest),body(P::Neck),
                ExternalProportion::uniform(root),s.applied);
            const bool fixed=s.updates&&root==s.lastRoot&&scale==s.applied;
            ApplyDisplayScale(s.display,scale,s.applied);
            auto& jacket=s.jacket;
            if(!jacket.chains.empty())try{
                jacket.sample([&](const std::string&,void* h){return matrix(h);});
                for(auto& c:jacket.chains)for(auto& l:c.links){
                    if(fixed&&l.last==l.world)continue;
                    auto p=ExternalCloth::col(l.world,12);
                    auto q=Scsp::Jacket::rotation(l.world);
                    void* args[]{p.data(),q.data()};
                    Call(s.write,require(handleTarget_(l.proxy),"SCSP jacket proxy"),args);
                    l.last=l.world;
                }
            }catch(...){
                if(!s.updates)throw;
                jacket.failed=true;
            }
            for(size_t linkId=0;linkId<s.links.size();++linkId){
                auto& link=s.links[linkId];
                const auto& w=link.sample;
                RigPoint p=offsets[link.joint];
                for(int i=0;i<3;++i)p[i]+=w[12+i];
                auto node=require(handleTarget_(link.native),"SCSP source");
                auto proxy=require(handleTarget_(link.proxy),"SCSP skin transform");
                std::array<float,4> rotation{};
                auto box=require(Call(s.rotation,node),"SCSP rotation");
                std::memcpy(rotation.data(),unbox_(box),sizeof(rotation));
                if(link.swing){
                    if(auto helper=handleTarget_(link.swing)){
                        if(auto value=Call(s.rotation,helper)){
                            Scsp::Pivots::Rotation swing{};
                            std::memcpy(swing.data(),unbox_(value),sizeof(swing));
                            rotation=Scsp::Pivots::proximal(rotation,swing);
                        }
                    }
                }
                s.adjustment.apply(link.armSegment,p,rotation);
                if(fixed&&p==link.lastPosition&&rotation==link.lastRotation){++s.skipped;continue;}
                void* args[]{p.data(),rotation.data()};
                Call(s.write,proxy,args);
                link.lastPosition=p;link.lastRotation=rotation;
            }
            s.lastRoot=root;
            s.timing.commit(frameId,frame[Scsp::Pivots::Head]);
            ++s.updates;
        }catch(...){s.failed=true;Trace("SCSP pose update stopped");}
    }
    void TickSurface(ExternalDriver::Surface& s){
        if(!s.material||s.failed)return;
        try{
            auto head=handleTarget_(s.head),mat=handleTarget_(s.material),key=handleTarget_(s.key);
            if(!head||!mat||!key)throw std::runtime_error("Live surface expired");
            auto box=Call(s.inverse,head);
            if(!box)throw std::runtime_error("Missing reflection frame");
            RigMatrix frame{};
            std::memcpy(frame.data(),unbox_(box),sizeof(frame));
            for(int j=0;j<3;++j)frame[12+j]-=s.origin[j];
            void* args[]{key,frame.data()};
            Call(s.set,mat,args);
            ++s.updates;
        }catch(...){s.failed=true;Trace("Live surface matrix update failed");}
    }
    void TickScspRim(ExternalDriver& d){
        auto& r=d.rim;
        if(!r.main||r.failed||r.parts.empty())return;
        try{
            auto camera=Call(r.main);if(!camera)return;
            const auto& pose=d.sourcePose;
            const auto& head=pose.timing.shown;
            const bool sampled=!pose.failed&&pose.updates;
            RigPoint p{head[12],head[13],head[14]};
            if(!sampled){
                auto node=handleTarget_(r.head);if(!node)return;
                auto position=Call(r.position,node);if(!position)return;
                std::memcpy(p.data(),unbox_(position),sizeof(p));
            }
            auto view=Call(r.view,camera);if(!view)return;
            RigMatrix m{},cameraView{};
            std::memcpy(cameraView.data(),unbox_(view),sizeof(cameraView));
            p=EyePoint(cameraView,p);
            auto projection=Call(r.projection,camera);if(!projection)return;
            std::memcpy(m.data(),unbox_(projection),sizeof(m));
            float w=m[3]*p[0]+m[7]*p[1]+m[11]*p[2]+m[15];
            if(!(w>.001f))return;
            // Project a 1.6 m reference height. Perspective and orthographic
            // cameras both include zoom in the vertical projection coefficient.
            int step=Scsp::rimStep(.8f*std::abs(m[5])/w);
            if(step==r.step)return;
            for(auto& part:r.parts){
                auto mesh=handleTarget_(part.mesh),buf=handleTarget_(part.buffer);
                if(!mesh||!buf||arrayLength_(buf)!=part.count)throw std::runtime_error("SCSP rim buffer");
                auto data=static_cast<unsigned char*>(buf)+4*sizeof(void*);
                bool changed=false;
                for(const auto& v:part.vertices){
                    auto& a=data[4*v.index+3];
                    auto next=v.alpha(step,a);
                    changed|=next!=a;a=next;
                }
                if(changed){void* args[]{buf};Call(part.write,mesh,args);++r.writes;}
            }
            r.step=step;
        }catch(...){r.failed=true;Trace("SCSP rim update stopped");}
    }
#ifdef GKMS_ACTORS_INTEGRATED
    // GetNativeIndexBufferPtr can synchronize with the render thread. Query
    // once after the final mesh upload. Missing APIs and changed layouts
    // leave the renderer on the original path.
    void BindVertexStreams(ExternalDriver& d) noexcept {
        if(!VertexStream::enabled()||d.vertexStreams)return;
        try{
            auto api=Method(Class("UnityEngine","SystemInfo"),"get_graphicsDeviceType",0,true);
            if(!api||TypeName(result_(api))!="UnityEngine.Rendering.GraphicsDeviceType")return;
            auto type=Call(api);
            if(!type||*static_cast<int*>(unbox_(type))!=2)return; // Direct3D11
            auto getIndex=Method(Class("UnityEngine","Mesh"),"GetNativeIndexBufferPtr",0);
            if(!getIndex||TypeName(result_(getIndex))!="System.IntPtr")return;
            auto group=std::make_shared<VertexStream::Group>();
            for(auto& part:d.shading){
                auto renderer=handleTarget_(part.target);
                if(!renderer)continue;
                Pin mesh(*this,Call(On(renderer,"get_sharedMesh"),renderer));
                if(!mesh.Get())continue;
                int n=Int(mesh.Get(),"get_vertexCount");
                if(n<1024||n>65535||Int(mesh.Get(),"get_subMeshCount")!=1)continue;
                auto value=Call(getIndex,mesh.Get());
                auto ptr=value?*static_cast<IUnknown**>(unbox_(value)):nullptr;
                VertexStream::ComPtr<ID3D11Buffer> buffer;
                if(ptr&&SUCCEEDED(ptr->QueryInterface(IID_PPV_ARGS(&buffer))))
                    group->add(buffer.Get(),UINT(n));
            }
            if(VertexStream::publish(group))d.vertexStreams=std::move(group);
        }catch(...){Trace("SCSP vertex streams unavailable, using original buffers");}
    }
#endif
    void ForgetRig(int id){
        auto i=externalDrivers_.find(id);if(i==externalDrivers_.end())return;
        if(i->second.suspendedSkins)SyncOffscreen(i->second,false);
#ifdef GKMS_ACTORS_INTEGRATED
        VertexStream::remove(i->second.vertexStreams);
#endif
        ClearGripSource(i->second.grip);
        auto releaseBundle=[&](const std::filesystem::path& path){
            auto bundle=surfaceBundles_.find(path);
            if(bundle!=surfaceBundles_.end()&&!--bundle->second.users){
                auto handle=bundle->second.handle;
                try{
                    if(auto obj=handleTarget_(handle)){
                        bool all=true;void* args[]{&all};
                        Call(On(obj,"Unload",1),obj,args);
                    }
                }catch(...){Trace("Live surface unload failed");}
                freeHandle_(handle);
                surfaceBundles_.erase(bundle);
            }
        };
        releaseBundle(i->second.surface.dressBundle);
        releaseBundle(i->second.surface.bundle);
        for(auto h:i->second.pins)if(h)freeHandle_(h);
        externalDrivers_.erase(i);
        if(externalDrivers_.empty())ReleaseLightList();
    }
    uint64_t faceGeneration_{};
    void UpdateFaceTuning(FaceTuning::Channel& channel,const std::vector<SceneActor>& actors,int scene){
        using namespace FaceTuning;
        std::vector<Edit> edits;
        if(!channel.take(edits))return;
        std::vector<Row> rows;
        std::string message;
        for(const auto& edit:edits){
            auto it=externalDrivers_.find(edit.target.instance);
            if(!scene||scene!=edit.target.scene||it==externalDrivers_.end()||
               it->second.tuning.target!=edit.target||it->second.tuning.maps.empty()){
                message="人物已变化，请重新选择";continue;
            }
            auto& d=it->second;
            auto& live=d.tuning;
            if(Busy()||Faulted()||!edit.values.valid()){
                message="当前不可调整，请稍后再试";continue;
            }
            // Keep the original managed texture and its material bindings.
            // Allocate a reusable Color32 buffer only for a face being edited.
            auto upload=[&](FaceTuning::Values values){
                for(auto& m:live.maps){
                    auto texture=handleTarget_(m.texture);
                    if(!texture)throw std::runtime_error("Face texture expired");
                    if(!m.pixels){
                        auto color=Class("UnityEngine","Color32");
                        auto data=color?arrayNew_(color,m.mask.size()):nullptr;
                        m.pixels=data?newHandle_(data,false):nullptr;
                        if(!m.pixels)throw std::runtime_error("Face buffer unavailable");
                        d.pins.push_back(m.pixels);
                    }
                    auto array=handleTarget_(m.pixels);
                    if(!array||arrayLength_(array)!=m.mask.size())throw std::runtime_error("Face buffer expired");
                    auto pixels=reinterpret_cast<FaceTuning::Texel*>(static_cast<char*>(array)+4*sizeof(void*));
                    FaceTuning::render(values,m.mask,pixels);
                    auto write=On(texture,"SetPixels32",1),apply=On(texture,"Apply",2);
                    if(!write||!apply)throw std::runtime_error("Face texture API unavailable");
                    void* args[]{array};Call(write,texture,args);
                    bool mip=true,release=false;
                    void* flags[]{&mip,&release};Call(apply,texture,flags);
                }
            };
            if(edit.values!=live.current){
                try{upload(edit.values);}
                catch(...){
                    try{upload(live.current);}catch(...){Trace("Face preview rollback unavailable");}
                    message="面部贴图更新失败，请重新导入人物";continue;
                }
                live.current=edit.values;
                auto& shade=d.report["sourceFaceShade"];
                shade["base"]=live.current.base;
                shade["strength"]=live.current.shade;
                shade["previewUpdates"]=++live.updates;
            }
            message.clear();
            if(edit.save){
                try{
                    FaceTuning::save(externalBundle.parent_path().parent_path(),live.current);
                    message="已保存，之后导入的 SCSP 人物将使用这组参数";
                }catch(...){message="预览已生效，保存失败。请检查 TranslatorFit.json 和目录写入权限";}
            }
        }
        if(scene)for(auto& [id,d]:externalDrivers_){
            auto& live=d.tuning;
            if(live.maps.empty()||live.target.scene!=scene)continue;
            auto actor=std::find_if(actors.begin(),actors.end(),[&](const auto& a){
                return a.instance==id&&a.scene==scene;
            });
            auto name=actor==actors.end()?d.report.value("externalId",""):actor->name;
            if(name.find(std::to_string(id))==std::string::npos)name+="  ("+std::to_string(id)+")";
            rows.push_back({live.target,std::move(name),live.initial,live.current});
        }
        channel.publish(std::move(rows),edits,std::move(message));
    }
    Json ExternalStatus(){
        auto rows=Json::array();
        for(auto& [id,d]:externalDrivers_){
            auto row=d.report;row["instance"]=id;row["faceTicks"]=d.ticks;row["faceWrites"]=d.writes;
#ifdef GKMS_ACTORS_INTEGRATED
            if(auto& g=d.vertexStreams)row["vertexStreams"]={{"registered",g->parts.size()},
                {"draws",g->draws.load()},{"copies",g->copies.load()},{"bytes",g->bytes.load()}};
#endif
            row["visibility"]={{"asleep",d.visibility.asleep},{"skips",d.visibility.skips},
                {"wakes",d.visibility.wakes},{"draws",d.shading.size()},
                {"suspendedSkins",d.suspendedSkins},{"skinErrors",d.skinErrors}};
            row["motionHold"]={{"active",d.hold.pose.held},{"reused",d.hold.pose.reused},
                {"captures",d.hold.pose.captures},{"controls",d.hold.controls.size()},
                {"bones",d.hold.bones.size()},{"draws",d.hold.draws.size()},{"failed",d.hold.failed}};
            if(!d.pmx.proxies.empty()){
                const auto& p=d.pmx;
                row["pmxBdefParts"]=p.streams.size();
                row["pmxStage"]={{"native",p.carriers.size()},{"proxies",p.proxies.size()},{"eyes",p.eyes.size()},
                    {"gripReady",p.stage.grip.available()},{"gripWeights",p.grip},{"wristErrorMm",p.wristErrorMm},
                    {"modelScale",p.stage.displayScale},{"bodyScale",p.inherited},{"displayScale",p.applied},
                    {"swingHairBones",p.hair.size()},{"swingHairSamples",p.hairSamples},
                    {"swingHairPeakMm",p.hairPeakMm},{"swingHairDeltaMm",p.hairDeltaMm},
                    {"updates",p.updates},{"skippedWrites",p.skipped},{"failed",p.failed},{"error",p.error},
                    {"frame",p.timing.frame},{"renderFrame",p.timing.renderFrame},
                    {"renders",p.timing.renders},{"fallbacks",p.timing.fallbacks}};
            }
            if(!d.sourcePose.links.empty())row["scspPivots"]={{"count",d.sourcePose.links.size()},
                {"bodyScale",d.sourcePose.applied},
                {"updates",d.sourcePose.updates},{"skippedWrites",d.sourcePose.skipped},{"error",d.sourcePose.failed},{"offsets",d.sourcePose.pivots.delta}};
            if(d.sourcePose.contact.ready){
                // Keep existing MCP fields. No hand or finger rotation is applied.
                row["scspPivots"]["handContactDegrees"]=std::array<float,2>{};
                row["scspPivots"]["indexContactDegrees"]=std::array<float,2>{};
                row["scspPivots"]["nativeFitReady"]=true;
                row["scspPivots"]["nativeWristShiftMm"]=d.sourcePose.adjustment.shiftMm;
            }
            if(!d.sourcePose.links.empty()){
                auto& t=d.sourcePose.timing;
                row["poseTiming"]={{"frame",t.frame},{"renders",t.renders},{"fallbacks",t.fallbacks},
                    {"earlyPairs",t.earlyPairs},{"earlyRepeats",t.earlyRepeats},{"renderPairs",t.renderPairs},
                    {"renderRepeats",t.renderRepeats},{"advancedLate",t.advancedLate},{"changedAfterTick",t.changedAfterTick}};
            }
            if(!d.rim.parts.empty())row["sourceRimDriver"]={{"parts",d.rim.parts.size()},
                {"step",d.rim.step},{"writes",d.rim.writes},{"active",d.rim.main&&!d.rim.failed}};
            if(d.lightKey)row["actorLighting"]={{"slot",d.lightSlot},{"writes",d.lightAssignments},{"materials",d.lightMaterials.size()}};
            row["grip"]={{"channels",d.grip.links.size()},{"weights",d.grip.current},{"actual",d.grip.actual},
                         {"ticks",d.grip.ticks},{"left",d.grip.left},{"right",d.grip.right},
                         {"shared",d.grip.shared},{"released",d.grip.released},
                         {"sourceErrors",d.grip.sourceErrors},{"poseErrors",d.grip.poseErrors},
                         {"writeErrors",d.grip.writeErrors},
                         {"bound",d.grip.source!=nullptr},{"writes",d.grip.writes},{"errors",d.grip.errors}};
            row["renderSync"]={{"events",d.liveWrites},{"colors",d.tints.size()},{"unchanged",d.unchanged},
                {"blockSources",d.blockSources.size()},{"blockReads",d.blockReads},{"blockWrites",d.blockWrites},
                {"emptySkips",d.emptySkips},{"emptyReads",d.emptyReads},{"blockClears",d.blockClears},
                {"hasBlockAvailable",bool(d.hasBlock)},{"blockError",d.shadingFailed},
                {"checks",d.liveChecks},{"mismatch",d.liveMismatch},{"writes",d.tintWrites},{"error",d.tintFailed||d.forwardFailed}};
            row["headMatrix"]={{"sources",d.faceMatrices.size()},{"writes",d.matrixWrites},{"error",d.matrixError}};
            row["hairFrame"]={{"sources",d.hairFrames.size()},{"writes",d.directionWrites},{"error",d.directionError}};
            auto& cloth=d.cloth;
            auto& jacket=d.sourcePose.jacket;
            row["jacket"]={{"chains",jacket.chains.size()},{"recovered",jacket.active},
                           {"recoveries",jacket.recoveries},{"error",jacket.failed}};
            const auto& perf=d.costs;
            row["contactTiming"]={{"frames",perf.frames},{"sampleNs",perf.sampleNs},
                {"hairStageNs",perf.hairStageNs},{"skirtStageNs",perf.skirtStageNs},
                {"panelSolveNs",perf.panelSolveNs},{"panelStageNs",perf.panelStageNs},
                {"reads",perf.reads},{"changedBones",perf.changedBones},{"tinyChanges",perf.tinyChanges},
                {"sleeveSearchNs",d.strands.sleeveSearchNs},{"surfaceRepairNs",d.strands.surfaceRepairNs},
                {"hairNs",perf.hairNs},{"skirtNs",perf.skirtNs},{"publishNs",perf.publishNs},
                {"panelNs",perf.panelNs},{"batchNs",perf.batchNs},{"totalNs",perf.totalNs}};
            auto& s=d.strands;
            auto& fit=d.tensile;
            row["panelFit"]={{"ticks",fit.ticks},{"edges",fit.edges.size()},{"failed",fit.failed},
                {"thighs",fit.thighs.size()},{"protected",fit.guarded},{"reach",fit.reach},
                {"orientationPasses",fit.reoriented},{"flipped",fit.flipped},{"checked",fit.checked},
                {"liningPairs",fit.lining.size()},{"reversedBefore",fit.splitBefore},{"reversedAfter",fit.splitAfter},
                {"stretched",fit.stretched},{"remaining",fit.remaining},{"limited",fit.limited},
                {"beforeMm",fit.worst*1000},{"afterMm",fit.result*1000},{"uploads",fit.uploads}};
            row["strandContact"]={{"samples",s.cloth.size()},{"segments",s.arms.size()},
                {"torsoTriangles",s.torso.shell.size()},{"torsoRaw",s.torso.rawHits},
                {"patchLimitMm",ExternalTorso::patchLimit*s.scale*1000},
                {"rollTriangles",s.rollShell.shell.size()},{"rollRaw",s.rollShell.rawHits},
                {"rollRemaining",s.rollShell.remainingHits},
                {"sleeveRaw",s.sleeves.rawHits},{"sleeveRemaining",s.sleeves.remainingHits},
                {"torsoRemaining",s.torso.remainingHits},{"torsoProjections",s.torso.contacts},
                {"ticks",s.ticks},{"contacts",s.contacts},{"uploads",s.uploads},{"failed",s.failed},
                {"tested",s.tested},{"rawDeep",s.rawDeep},{"remainingDeep",s.remainingDeep},
                {"improved",s.improved},{"peakMm",s.peak*1000}};
            const auto& drape=cloth.drape;
            const auto skirtNodes=drape.ribbons.empty()?cloth.cloth.size():drape.boundary;
            row["dynamicSkirt"]={{"vertices",skirtNodes},{"legSamples",cloth.legs.size()},
                {"ticks",cloth.ticks},{"contacts",cloth.contacts},{"uploads",cloth.uploads},
                {"limited",cloth.limited},{"layerPairs",cloth.layers.size()},{"peakMm",cloth.peak*1000},{"failed",cloth.failed}};
            if(!drape.ribbons.empty()){
                size_t active=0;float travel=0;
                for(const auto& part:drape.ribbons){
                    active+=part.peak>0;
                    travel=std::max(travel,part.peak);
                }
                row["dynamicSkirt"]["drape"]={{"branches",drape.ribbons.size()},
                    {"vertices",cloth.cloth.size()-drape.surfaceEnd},{"rimFaces",drape.topFaces.size()},
                    {"active",active},{"peakMm",travel*1000}};
            }
            row["skirtProxy"]={{"nodes",cloth.proxy.axis.size()},{"mapped",cloth.proxy.mapped},
                {"faces",cloth.faces.size()},{"possible",cloth.proxy.possible},
                {"visits",cloth.proxy.visits},{"rejected",cloth.proxy.rejected}};
            // Inspect actual hem travel only on request. Report in the hip
            // frame so a stage rotation or a jump cannot look like a fold.
            if(cloth.ticks&&!cloth.failed&&cloth.scale>0&&cloth.hip>=0){
                using C=ExternalCloth;
                const auto up=C::unit(C::col(cloth.skin[cloth.hip],4));
                float rest=0,posed=0,finalDrop=0;size_t count=0;
                for(size_t i=0;i<skirtNodes;++i){
                    auto p=cloth.cloth[i].rest;
                    float drop=cloth.center[1]-p[1];
                    if(drop<.09f)continue;
                    ++count;rest+=drop;
                    posed-=C::dot(up,cloth.posed[i])/cloth.scale;
                    auto world=C::point(cloth.blend[i],C::add(p,cloth.offset[i]));
                    finalDrop-=C::dot(up,C::sub(world,cloth.origin))/cloth.scale;
                }
                if(count)row["dynamicSkirt"]["hem"]={{"samples",count},{"restMm",rest*1000/count},
                    {"posedMm",posed*1000/count},{"finalMm",finalDrop*1000/count}};
            }
            if(d.teeth.renderer){
                row["teethWeights"]=d.teeth.last;
                row["teethError"]=d.teeth.failed;
            }
            if(d.lip.initialized){
                row["lipMotion"]={{"target",d.lip.before},{"applied",d.lip.after},{"spanMs",d.lip.spanMs},{"emptyHolds",d.lip.emptyHolds}};
                if(d.probeLips){
                    row["lipMotion"]["gaps"]=d.lip.gap;
                    auto& rows=row["lipMotion"]["trace"];rows=Json::array();
                    for(size_t i=0;i<d.lipRows.size();++i)rows.push_back(d.lipRows[(d.lipCursor+i)%d.lipRows.size()]);
                }
            }
            if(d.surface.material){
                row["gpuSurface"]["updates"]=d.surface.updates;
                row["gpuSurface"]["error"]=d.surface.failed;
            }
            if(d.hair.texture)row["reflection"]={{"updates",d.hair.updates},{"error",d.hair.failed},
                {"view",d.hair.last},{"samples",d.hair.samples.size()},{"matched",d.hair.matched},{"missing",d.hair.missing}};
            if(d.sekai.active){
                row["gaze"]["shapeTracking"]=d.sekai.tracking;
                row["gaze"]["shapeSamples"]=d.sekai.samples;
                row["gaze"]["shapeError"]=d.planeError;
                row["gaze"]["shapeBasis"]=d.sekai.basis;
            }
            if(!d.planes.empty()){
                row["gaze"]["uvWrites"]=d.uvWrites;
                row["gaze"]["planeError"]=d.planeError;
                for(auto& p:d.planes)row["gaze"]["planeInputs"].push_back(p.last);
            }
            // Sample the actual native eye rotations only on a diagnostic request.
            for(auto handle:d.eyes)if(handle)try{
                auto eye=handleTarget_(handle);
                if(eye)for(auto name:{"get_localPosition","get_localScale"}){
                    auto method=On(eye,name);
                    if(!method||fromType_(result_(method))!=Class("UnityEngine","Vector3"))continue;
                    if(auto value=Call(method,eye)){
                        RigPoint point{};
                        std::memcpy(point.data(),unbox_(value),sizeof(point));
                        row["gaze"][name+4].push_back(point);
                    }
                }
                auto get=eye?On(eye,"get_localRotation"):nullptr;
                if(!get||fromType_(result_(get))!=Class("UnityEngine","Quaternion"))continue;
                auto boxed=Call(get,eye);
                if(boxed){
                    std::array<float,4> q{};
                    std::memcpy(q.data(),unbox_(boxed),sizeof(q));
                    row["gaze"]["localRotations"].push_back(q);
                }
            }catch(...){row["gaze"]["diagnosticError"]=true;}
            if(d.read&&d.face&&!d.probes.empty())try{
                if(auto model=handleTarget_(d.face))for(auto& [name,index]:d.probes){
                    void* args[]{&index};
                    if(auto box=Call(d.read,model,args))row["gaze"]["nativeChannels"][name]=*static_cast<float*>(unbox_(box));
                }
            }catch(...){row["gaze"]["diagnosticError"]=true;}
            for(auto& b:d.brows)row["browMix"].push_back({
                {"offsetMm",b.last*SurfaceFit::BrowMix::range*10.f},{"failed",b.failed}});
            row["peak"]=d.peak;row["current"]=d.current;
            row["faceError"]=d.failed;row["links"]=d.links.size();rows.push_back(row);
        }
        return rows;
    }
    void TickHair(ExternalDriver::Hair& h){
        if(!h.texture||h.failed)return;
        try{
            auto renderer=handleTarget_(h.renderer);
            if(!renderer)return;
            if(auto visible=Call(h.visible,renderer);!visible||!*static_cast<bool*>(unbox_(visible)))return;
            auto head=handleTarget_(h.head);
            auto camera=Call(h.main);
            if(!camera||!head)return;
            auto transform=Call(On(camera,"get_transform"),camera);
            if(!transform)return;
            auto boxed=Call(On(transform,"get_position"),transform);
            if(!boxed)return;
            RigPoint position{};
            std::memcpy(position.data(),unbox_(boxed),sizeof(position));
            RigMatrix inverse{};
            auto matrix=Call(h.inverse,head);
            if(!matrix)return;
            std::memcpy(inverse.data(),unbox_(matrix),sizeof(inverse));
            auto point=EyePoint(inverse,position);
            point[1]-=.066f;
            auto view=HairField::unit(point);
            if(!std::isfinite(HairField::dot(view,view))||HairField::dot(view,h.last)>.999995f)return;
            auto buffer=handleTarget_(h.pixels),texture=handleTarget_(h.texture);
            if(!buffer||!texture||arrayLength_(buffer)!=h.albedo.size())throw std::runtime_error("Hair buffer");
            auto data=static_cast<char*>(buffer)+4*sizeof(void*);
            h.render(view,reinterpret_cast<HairField::Pixel*>(data),h.gain);
            void* args[]{buffer};Call(h.write,texture,args);
            bool mip=true,discard=false;void* apply[]{&mip,&discard};Call(h.upload,texture,apply);
            h.last=view;++h.updates;
        }catch(...){h.failed=true;Trace("Live hair reflection stopped");}
    }
    void TickEyeVisibility(ExternalDriver& d){
        auto& g=d.eyeVisibility;
        if(g.renderers.empty()||g.failed)return;
        try{
            auto camera=Call(g.main),head=handleTarget_(g.head);
            bool hide=false;
            if(camera&&head){
                auto tr=Call(On(camera,"get_transform"),camera);
                auto pos=tr?Call(On(tr,"get_position"),tr):nullptr;
                if(!pos)return;
                RigPoint v{};
                std::memcpy(v.data(),unbox_(pos),sizeof(v));
                auto inv=Call(g.inverse,head);if(!inv)return;
                RigMatrix m{};std::memcpy(m.data(),unbox_(inv),sizeof(m));
                auto local=HairField::unit(EyePoint(m,v));
                // The carrier's local axes need not match the imported
                // face. Transform bind-space +Z as a direction.
                auto forward=HairField::unit({g.bind[8],g.bind[9],g.bind[10]});
                float facing=HairField::dot(local,forward);
                hide=std::isfinite(facing)&&facing<(g.hidden?-.025f:-.075f);
            }
            if(hide==g.hidden)return;
            bool value=g.useEnabled?!hide:hide;
            for(auto h:g.renderers)if(auto renderer=handleTarget_(h)){
                void* args[]{&value};Call(g.hide,renderer,args);
            }
            g.hidden=hide;
            d.report["rearEyeHidden"]=hide;
        }catch(...){
            g.failed=true;
            bool off=g.useEnabled;void* args[]{&off};
            for(auto h:g.renderers)try{if(auto renderer=handleTarget_(h))Call(g.hide,renderer,args);}catch(...){}
            d.report["rearEyeError"]=true;
        }
    }
    template<class Solver> bool SampleCloth(Solver& c,ExternalDriver::ContactStats& stats,
            const std::vector<RigMatrix>* modelPose=nullptr){
        if(c.failed||c.used.empty())return false;
        try{
            bool changed=!c.ticks;
            for(int k:c.used){
                RigMatrix pose{};
                if(modelPose)pose=modelPose->at(k); // Already includes the bind matrix.
                else{
                    auto bone=handleTarget_(c.handles[k]);
                    auto value=bone?Call(c.read,bone):nullptr;
                    if(!value)throw std::runtime_error("Cloth bone unavailable");
                    RigMatrix m{};std::memcpy(m.data(),unbox_(value),sizeof(m));
                    pose=c.compose(m,c.bind[k]);
                    ++stats.reads;
                }
                if(pose!=c.skin[k]){
                    ++stats.changedBones;
                    stats.tinyChanges+=ExternalFrame::same(pose,c.skin[k]);
                    changed=true;
                }
                c.skin[k]=pose;
            }
            return changed;
        }catch(...){c.failed=true;return true;} // Restore on the Unity thread.
    }
    template<class Solver> static void SolveCloth(Solver& c) noexcept {
        if(!c.failed)try{c.solve();}catch(...){c.failed=true;}
    }
    template<class Solver> void PublishCloth(Solver& c){
        auto upload=[&](ExternalCloth::Panel& p,bool restore){
            if(!p.mesh)return;
            auto mesh=handleTarget_(p.mesh),buffer=handleTarget_(p.buffer);
            if(!mesh||!buffer||arrayLength_(buffer)!=p.count)throw std::runtime_error("Cloth buffer");
            auto data=static_cast<char*>(buffer)+4*sizeof(void*);
            const bool bulk=!restore&&p.publish.ready(p);
            bool changed=false;
            if(bulk)changed=p.publish.positions(data,p.stagedPositions.data());
            else for(auto [j,i]:p.links){
                auto v=c.cloth[i].rest;
                if(!restore)v=p.stagedPositions.empty()?c.add(v,c.offset[i]):p.stagedPositions[j];
                auto dst=data+j*sizeof(RigPoint);
                if(std::memcmp(dst,v.data(),sizeof(v))){
                    std::memcpy(dst,v.data(),sizeof(v));changed=true;
                }
            }
            if(changed||restore){
                void* args[]{buffer};Call(c.write,mesh,args);++c.uploads;
                if(p.normalBuffer&&!p.patches.empty()){
                    auto arrayData=[&](void* array){
                        if(!array||arrayLength_(array)!=p.count)throw std::runtime_error("Cloth direction buffer");
                        return static_cast<char*>(array)+4*sizeof(void*);
                    };
                    auto n=handleTarget_(p.normalBuffer);
                    auto t=p.tangentBuffer?handleTarget_(p.tangentBuffer):nullptr;
                    auto normals=reinterpret_cast<RigPoint*>(arrayData(n));
                    auto tangents=p.tangentBuffer?reinterpret_cast<ExternalCloth::Panel::T*>(arrayData(t)):nullptr;
                    if(bulk)p.publish.directions(p,normals,tangents);
                    else if(!restore&&!p.stagedNormals.empty())p.copyFrames(normals,tangents);
                    else p.updateFrames(reinterpret_cast<const RigPoint*>(data),normals,tangents,restore);
                    args[0]=n;Call(p.setNormals,mesh,args);
                    if(t){args[0]=t;Call(p.setTangents,mesh,args);}
                }
            }
        };
        try{
            if(c.failed)throw std::runtime_error("Cloth update failed");
            for(auto& p:c.parts)upload(p,false);
            if(c.ticks==1||c.ticks==120)
                Trace((std::string(std::is_same_v<Solver,ExternalStrands>?"External strand contact tick=":"External skirt collision tick=")+std::to_string(c.ticks)+
                       " panels="+std::to_string(c.faces.size())+" legSamples="+std::to_string(c.legs.size())+
                       " contacts="+std::to_string(c.contacts)+" uploads="+std::to_string(c.uploads)+
                       " peakMm="+std::to_string(c.peak*1000)+" limited="+std::to_string(c.limited)).c_str());
        }catch(...){
            c.failed=true;
            for(auto& p:c.parts)try{upload(p,true);}catch(...){}
            Trace(std::is_same_v<Solver,ExternalStrands>?"External strand contact stopped":"External skirt collision stopped");
        }
    }
    bool HasExternalSurfaces()const{return !externalDrivers_.empty();}
    int liveUniformIds[4]{};
    void* LiveSetterAddress(int kind){
        auto shader=Class("UnityEngine","Shader"),mat=Class("UnityEngine","Material");
        if(!shader||!mat)return nullptr;
        auto prop=Method(shader,"PropertyToID",1,true,{0x0e});
        if(!prop||typeCode_(result_(prop))!=8)return nullptr;
        const char* keys[]={"_HeadDirection","_HeadUpDirection","_HeadXAxisReflectionMatrix","_MultiplyColor"};
        for(int i=0;i<4;++i){
            Pin key(*this,NewManagedString(keys[i]));void* args[]{key.Get()};
            auto box=Call(prop,nullptr,args);if(!box)return nullptr;
            liveUniformIds[i]=*static_cast<int*>(unbox_(box));
        }
        const char* names[]={"SetVector","SetMatrix","SetColor"};
        const char* types[]={"Vector4","Matrix4x4","Color"};
        auto fn=Method(mat,names[kind],2,false,{8,0x11});
        auto type=Class("UnityEngine",types[kind]);uint32_t alignment{};
        if(!fn||typeCode_(result_(fn))!=1||!type||fromType_(param_(fn,1))!=type||
           valueSize_(type,&alignment)!=(kind==1?64:16))return nullptr;
        return *static_cast<void* const*>(fn);
    }
    // VL writes by property ID. Forward to our own copies by name. Never
    // modify a carrier or call back through the same public overload.
    void ForwardLiveUniform(int kind,void* material,int property,const float* value){
        int index=kind==0?(property==liveUniformIds[0]?0:1):kind+1;
        if(!material||!value||property!=liveUniformIds[index])return;
        int count=kind==1?16:4;
        for(int i=0;i<count;++i)if(!std::isfinite(value[i]))return;
        for(auto& [id,d]:externalDrivers_){
            if(d.forwardFailed)continue;
            auto relay=[&](auto& group,size_t& events,float* previous,void* keyHandle,const void* setter,const void* getter){
                if(handleTarget_(group.source)!=material)return false;
                ++d.liveWrites[index];
                auto seq=events++;
                // VL continuously reasserts even a neutral tint. Avoid a
                // managed call per submesh unless the value actually changed.
                if(seq%120!=0&&group.initialized&&!std::memcmp(value,previous,count*sizeof(float))){
                    ++d.unchanged;
                    return false;
                }
                auto key=handleTarget_(keyHandle);
                if(!key||!setter||!getter)return false;
                std::array<float,16> copy{};
                std::copy_n(value,count,copy.begin());
                void* args[]{key,copy.data()};
                for(auto h:group.targets)if(auto dest=handleTarget_(h)){
                    Call(setter,dest,args);
                    if(seq%120==0){
                        auto box=Call(getter,dest,args);
                        if(!box||std::memcmp(unbox_(box),copy.data(),count*sizeof(float)))++d.liveMismatch;
                        ++d.liveChecks;
                    }
                }
                return true;
            };
            try{
                if(kind==0){
                    for(auto& g:d.hairFrames)if(relay(g,g.events[index],g.previous[index].data(),d.directionKeys[index],d.writeDirection,d.readDirection)){
                        std::copy_n(value,4,g.previous[index].begin());d.directionWrites+=g.targets.size();break;
                    }
                }else if(kind==1){
                    for(auto& g:d.faceMatrices)if(relay(g,g.events,g.previous.data(),d.reflectionName,d.writeReflection,d.readReflection)){
                        std::copy_n(value,16,g.previous.begin());d.matrixWrites+=g.targets.size();break;
                    }
                }else{
                    for(auto& g:d.tints)if(relay(g,g.events,g.previous.data(),d.tintKey,d.setTint,d.getTint)){
                        std::copy_n(value,4,g.previous.begin());d.tintWrites+=g.targets.size();break;
                    }
                }
            }catch(...){d.forwardFailed=true;}
        }
    }
    const void* poseFrameMethod_{};
    using ContactClock=std::chrono::steady_clock;
    struct ContactTimer {
        uint64_t& total;
        ContactClock::time_point start=ContactClock::now();
        ~ContactTimer(){total+=std::chrono::duration_cast<std::chrono::nanoseconds>(ContactClock::now()-start).count();}
    };
    template<class Solver> struct ContactTask {
        Solver* solver{};
        uint64_t* elapsed{};
        uint64_t* staging{};
        void operator()() noexcept {
            {ContactTimer timer{*elapsed};SolveCloth(*solver);}
            if(solver->failed||!staging)return;
            ContactTimer timer{*staging};
            try{
                for(auto& p:solver->parts)if(p.mesh)p.stage(solver->cloth,solver->offset);
            }catch(...){
                // Low memory: publish with the original synchronous path.
                for(auto& p:solver->parts){
                    p.stagedPositions.clear();p.stagedNormals.clear();p.stagedTangents.clear();
                }
            }
        }
    };
    const void *externalForceOff_{},*externalEnabled_{};
    bool externalVisibilityChecked_{};
    void SyncOffscreen(ExternalDriver& d,bool sleep){
        d.suspendedSkins=0;
        for(auto& draw:d.shading){
            try{
                if(auto r=handleTarget_(draw.target)){
                    auto set=On(r,"set_updateWhenOffscreen",1);
                    if(set)draw.offscreen.sync(sleep,[&]{
                        auto get=On(r,"get_updateWhenOffscreen");
                        auto value=get?Call(get,r):nullptr;
                        return value&&*static_cast<bool*>(unbox_(value));
                    },[&](bool on){
                        void* args[]{&on};
                        Call(set,r,args);
                    });
                }
            }catch(...){++d.skinErrors;}
            d.suspendedSkins+=draw.offscreen.changed;
        }
    }
    bool SkipHiddenSurface(ExternalDriver& d){
        using Draw=ExternalVisibility::Draw;
        if(!externalVisibilityChecked_){
            if(auto renderer=Class("UnityEngine","Renderer")){
                auto getter=[&](const char* name)->const void*{
                    auto m=Method(renderer,name,0);
                    return m&&typeCode_(result_(m))==2?m:nullptr;
                };
                externalForceOff_=getter("get_forceRenderingOff");
                externalEnabled_=getter("get_enabled");
                externalVisibilityChecked_=true;
            }
        }
        const bool sleeping=d.visibility.asleep;
        const bool skip=d.visibility.skip(d.shading.size(),d.capture.frame||d.probeLips,[&](size_t i){
            if(!externalEnabled_)return Draw::Unknown;
            try{
                auto r=handleTarget_(d.shading[i].target);
                if(!r)return Draw::Unknown;
                // Stage falls back to enabled alone on stripped Unity players.
                // isVisible may be false for a single camera and is never used.
                auto enabled=Call(externalEnabled_,r);
                if(!enabled)return Draw::Unknown;
                if(!*static_cast<bool*>(unbox_(enabled)))return Draw::Disabled;
                if(!externalForceOff_)return Draw::Unmasked;
                auto force=Call(externalForceOff_,r);
                if(!force)return Draw::Unknown;
                return *static_cast<bool*>(unbox_(force))?Draw::Forced:Draw::Unmasked;
            }catch(...){return Draw::Unknown;}
        });
        if(skip!=sleeping||(!skip&&d.suspendedSkins))SyncOffscreen(d,skip);
        if(skip&&!sleeping){
            // Restore any held Motion palette. Do not stop the live animator.
            HoldExternal(d.hold,nullptr,{});
        }else if(!skip&&sleeping){
            // The next visible pose may be a different song or a seek.
            d.cloth.resetHistory();
            d.strands.resetHistory();
            d.lip.initialized=false;d.lip.hadChannels=false;
        }
        return skip;
    }
    void TickExternalFaces(const ExternalPause::Api& motion,bool defer,bool render=false){
        std::optional<std::vector<void*>> constraints;
        GripChannels::Discovery discovery(nextGripDiscovery_);
        std::optional<ExternalPause> pause;
        std::optional<int> frameId;
        struct Pending {
            ExternalDriver* driver{};
            std::optional<GripChannels::Mix> grip;
            ContactTask<ExternalStrands> hair;
            ContactTask<ExternalCloth> skirt;
            ContactTask<ExternalPanelFit> panel;
            ContactStreams* early{};
        };
        std::vector<Pending> pending;
        pending.reserve(externalDrivers_.size());
        // Destroy jobs before pending, including on a failed sample. Large
        // casts keep the single bounded batch. Only SCSP has independent
        // per-driver streams ready for upload before the global PMX pass.
        const auto drivers=externalDrivers_.size();
        // Keep overlapping the two independent solvers with the main-thread
        // face work even when the last hidden carrier has been removed.
        const bool independent=(render||!defer)&&drivers>0&&drivers<=ContactBatch::maxWorkers&&
            std::all_of(externalDrivers_.begin(),externalDrivers_.end(),[](const auto& entry){
                const auto& d=entry.second;
                return !d.sourcePose.links.empty()&&d.pmx.proxies.empty()&&d.pmx.streams.empty()&&
                       d.tensile.used.empty();
            });
        ContactUploads uploads; // Outlives all jobs, even during unwinding.
        std::vector<ContactStreams> groups(independent?drivers:0);
        ContactOrder<decltype(externalDrivers_)::value_type> order;
        if(independent){
            // Preallocate fixed slots in map order. A hidden or already sampled
            // driver leaves its slot empty. No job points into sorted storage.
            pending.resize(drivers);
            for(auto& entry:externalDrivers_)order.add(entry,entry.second.costs.recent.estimate);
        }
        ContactBatch batch;
        batch.tasks.reserve(2*externalDrivers_.size());
        auto next=externalDrivers_.begin();
        for(size_t n=0;n<drivers;++n){
            auto& [id,d]=independent?*order.entries[n].item:*next++;
            auto& pose=d.sourcePose;
            auto& pmx=d.pmx;
            const bool stage=!pmx.proxies.empty();
            if(!stage&&pose.links.empty()){
                if(render)continue;
            }else{
                if(!frameId){
                    frameId=-1;
                    try{
                        if(!poseFrameMethod_)if(auto t=Class("UnityEngine","Time"))poseFrameMethod_=Method(t,"get_frameCount",0,true);
                        if(poseFrameMethod_)if(auto box=Call(poseFrameMethod_))std::memcpy(&*frameId,unbox_(box),sizeof(int));
                    }catch(...){}
                }
                if(!render&&defer){
                    if(!stage&&!d.visibility.asleep)try{pose.timing.observe(*frameId,SourceMatrix(pose,pose.joints[Scsp::Pivots::Head]));}catch(...){}
                    continue;
                }
            }
            if(!d.attachments.empty()&&std::chrono::steady_clock::now()>=d.nextAttachmentCheck){
                d.nextAttachmentCheck=std::chrono::steady_clock::now()+std::chrono::milliseconds(200);
                for(auto& a:d.attachments){
                    std::error_code ec;
                    bool visible=a.defaultVisible!=std::filesystem::exists(a.marker,ec);
                    if(ec||visible==a.visible)continue;
                    try{
                        if(auto child=handleTarget_(a.child)){
                            void* args[]{&visible};
                            Call(a.active,child,args);
                            a.visible=visible;
                        }
                    }catch(...){Trace("External attachment visibility failed");}
                }
            }
            if(SkipHiddenSurface(d))continue;
            if(stage){
                if(pmx.failed||!pmx.timing.begin(*frameId,render))continue;
            }else if(!pose.links.empty()&&!pose.timing.begin(*frameId,render))continue;
            ++d.costs.frames;
            ContactTimer total{d.costs.totalNs};
            auto grip=SampleGrip(d.grip,discovery,constraints,stage&&pmx.stage.grip.available());
            auto& item=independent?pending[order.entries[n].ordinal]:pending.emplace_back();
            item.driver=&d;item.grip=grip;
            if(!d.hold.controls.empty()){
                if(!pause)pause=ExternalPause::read(motion);
                if(HoldExternal(d.hold,pose.failed?nullptr:pause->find(id),grip.value_or(GripChannels::Mix{}))){
                    auto& timing=stage?pmx.timing:pose.timing;
                    timing.commit(frameId.value_or(-1),timing.shown);
                    continue;
                }
            }
            if(stage){
                TickPmxStage(pmx,frameId.value_or(-1),grip.value_or(GripChannels::Mix{}),&d.grip);
                if(pmx.failed){pending.pop_back();continue;}
            }else TickSourcePose(d.sourcePose,frameId.value_or(-1),grip.value_or(GripChannels::Mix{}));
            if(!d.tensile.used.empty()){
                ContactTimer timer{d.costs.panelNs};
                // PMX draws the offsets directly and keeps its own surface frames.
                // Use the same model-space matrices as PublishPmx, before
                // the display root adds scale and world-space rounding.
                if(SampleCloth(d.tensile,d.costs,stage?&pmx.palette:nullptr))
                    item.panel={&d.tensile,&d.costs.panelSolveNs,pmx.streams.empty()?&d.costs.panelStageNs:nullptr};
            }
            {
                ContactTimer sample{d.costs.sampleNs};
                if(SampleCloth(d.cloth,d.costs))item.skirt={&d.cloth,&d.costs.skirtNs,&d.costs.skirtStageNs};
                if(SampleCloth(d.strands,d.costs))item.hair={&d.strands,&d.costs.hairNs,&d.costs.hairStageNs};
            }
            if(independent&&(item.hair.solver||item.skirt.solver)){
                item.early=&groups[order.entries[n].ordinal];
                uploads.start(*item.early,order.entries[n].ordinal,
                              item.hair.solver?&item.hair:nullptr,item.skirt.solver?&item.skirt:nullptr);
            }
        }
        if(pending.empty())return;
        // Launch expensive strand searches first. Never call Unity from a job.
        for(auto& p:pending)if(!p.early&&p.hair.solver)batch.add(p.hair);
        for(auto& p:pending)if(!p.early&&p.skirt.solver)batch.add(p.skirt);
        for(auto& p:pending)if(!p.early&&p.panel.solver)batch.add(p.panel);
        uint64_t wall=0;
        if(!batch.tasks.empty()){ContactTimer wait{wall};batch.solve();}
        for(auto& item:pending){
            if(!item.driver)continue;
            auto& d=*item.driver;
            auto& grip=item.grip;
            ContactTimer total{d.costs.totalNs}; // Unity work only, excluding the batch.
            if(!item.early){
                ContactTimer timer{d.costs.publishNs};
                if(item.skirt.solver&&d.pmx.streams.empty())PublishCloth(d.cloth);
                if(item.hair.solver&&d.pmx.streams.empty())PublishCloth(d.strands);
            }
            if(item.panel.solver&&d.pmx.streams.empty()){
                ContactTimer timer{d.costs.panelNs};
                PublishCloth(d.tensile);
            }
            if(grip)TickGrip(d.grip,*grip);
            SampleCapture(d.capture);
            TickEyeVisibility(d);
            TickHair(d.hair);
            TickSurface(d.surface);
            TickScspRim(d);
            if(!d.tintFailed&&!d.tints.empty())try{
                auto key=handleTarget_(d.tintKey);
                if(!key)throw std::runtime_error("Released tint key");
                for(auto& group:d.tints){
                    auto source=handleTarget_(group.source);
                    if(!source)continue;
                    void* args[]{key};
                    auto box=Call(d.getTint,source,args);
                    std::array<float,4> value{};
                    uint32_t align{};
                    if(!box||valueSize_(objectClass_(box),&align)!=sizeof(value))throw std::runtime_error("Invalid tint");
                    std::memcpy(value.data(),unbox_(box),sizeof(value));
                    if(group.initialized&&group.previous==value)continue;
                    if(!std::all_of(value.begin(),value.end(),[](float f){return std::isfinite(f);}))continue;
                    void* setArgs[]{key,value.data()};
                    for(auto h:group.targets)if(auto dest=handleTarget_(h)){
                        Call(d.setTint,dest,setArgs);
                        ++d.tintWrites;
                    }
                    group.previous=value;group.initialized=true;
                }
            }catch(...){d.tintFailed=true;Trace("External live tint unavailable");}
            if(!d.matrixError&&!d.faceMatrices.empty())try{
                auto key=handleTarget_(d.reflectionName);
                if(!key)throw std::runtime_error("Released matrix key");
                for(auto& group:d.faceMatrices){
                    auto src=handleTarget_(group.source);
                    if(!src)continue;
                    void* readArgs[]{key};
                    auto boxed=Call(d.readReflection,src,readArgs);
                    uint32_t align{};
                    if(!boxed||valueSize_(objectClass_(boxed),&align)!=sizeof(RigMatrix))
                        throw std::runtime_error("Invalid head reflection matrix");
                    RigMatrix value{};
                    std::memcpy(value.data(),unbox_(boxed),sizeof(value));
                    if(group.initialized&&group.previous==value)continue;
                    if(!std::all_of(value.begin(),value.end(),[](float f){return std::isfinite(f);}))continue;
                    void* writeArgs[]{key,value.data()};
                    for(auto handle:group.targets)if(auto dst=handleTarget_(handle)){
                        Call(d.writeReflection,dst,writeArgs);
                        ++d.matrixWrites;
                    }
                    group.previous=value;group.initialized=true;
                }
            }catch(...){d.matrixError=true;Trace("External face matrix sync unavailable");}
            // Both hair passes consume the animated head basis on the material itself.
            if(!d.directionError&&!d.hairFrames.empty())try{
                for(auto& group:d.hairFrames){
                    auto src=handleTarget_(group.source);
                    if(!src)continue;
                    decltype(group.previous) basis{};
                    for(size_t i=0;i<basis.size();++i){
                        void* args[]{handleTarget_(d.directionKeys[i])};
                        if(!args[0])throw std::runtime_error("Released hair key");
                        auto boxed=Call(d.readDirection,src,args);
                        uint32_t align{};
                        if(!boxed||valueSize_(objectClass_(boxed),&align)!=sizeof(basis[i]))
                            throw std::runtime_error("Invalid hair direction");
                        std::memcpy(basis[i].data(),unbox_(boxed),sizeof(basis[i]));
                        for(float v:basis[i])if(!std::isfinite(v))throw std::runtime_error("Nonfinite hair direction");
                    }
                    if(group.initialized&&group.previous==basis)continue;
                    for(auto handle:group.targets)if(auto dst=handleTarget_(handle)){
                        for(size_t i=0;i<basis.size();++i){
                            void* args[]{handleTarget_(d.directionKeys[i]),basis[i].data()};
                            Call(d.writeDirection,dst,args);
                        }
                        ++d.directionWrites;
                    }
                    group.previous=basis;group.initialized=true;
                }
            }catch(...){d.directionError=true;Trace("External hair direction sync unavailable");}
            if(!d.shadingFailed)try{
                // Snapshot each donor once per update. Never cache a nonempty
                // block across frames: native lighting may change any field.
                for(auto& group:d.blockSources){
                    auto src=handleTarget_(group.source),block=handleTarget_(group.block);
                    if(!src||!block)continue;
                    void* args[]{block};
                    Call(d.getBlock,src,args);++d.blockReads;
                    auto empty=d.blockEmpty?Call(d.blockEmpty,block):nullptr;
                    group.empty=empty&&*static_cast<bool*>(unbox_(empty));
                    if(group.empty)++d.emptyReads;
                }
                for(auto& pair:d.shading){
                    auto& group=d.blockSources[pair.group];
                    auto src=handleTarget_(pair.source),dst=handleTarget_(pair.target),block=handleTarget_(group.block);
                    if(!src||!dst||!block)continue;
                    if(group.empty){
                        // Private imported renderer. An empty object can itself
                        // keep HasPropertyBlock true. Clear its override instead.
                        if(d.hasBlock){
                            auto present=Call(d.hasBlock,dst);
                            if(present&&!*static_cast<bool*>(unbox_(present))){++d.emptySkips;continue;}
                        }else if(pair.cleared){++d.emptySkips;continue;}
                    }
                    void* args[]{group.empty?nullptr:block};
                    Call(d.setBlock,dst,args);++d.blockWrites;
                    pair.cleared=group.empty;
                    if(group.empty)++d.blockClears;
                }
            }catch(...){d.shadingFailed=true;d.report["shadingError"]=true;}
            if(!d.face||!d.read||!d.write||d.links.empty()||d.failed)continue;
            try{
                auto face=handleTarget_(d.face);if(!face)continue;
                std::map<int,float> values;
                auto read=[&](int channel){
                    if(channel<0)return 0.f;
                    if(!values.count(channel)){
                        void* args[]{&channel};
                        auto boxed=Call(d.read,face,args);if(!boxed)throw std::runtime_error("Empty face weight");
                        float v=*static_cast<float*>(unbox_(boxed));
                        if(!std::isfinite(v))throw std::runtime_error("Nonfinite face weight");
                        values[channel]=std::clamp(v,0.f,100.f);
                    }
                    return values[channel];
                };

                if((!d.planes.empty()||d.sekai.tracking)&&!d.planeError)try{
                    auto matrix=[&](void* pin,const char* key){
                        auto t=handleTarget_(pin);
                        auto m=t?On(t,key):nullptr;
                        if(!m||fromType_(result_(m))!=Class("UnityEngine","Matrix4x4"))
                            throw std::runtime_error("Eye matrix type");
                        auto boxed=Call(m,t);
                        if(!boxed)throw std::runtime_error("Eye matrix");
                        RigMatrix r{};
                        std::memcpy(r.data(),unbox_(boxed),sizeof(r));return r;
                    };
                    auto head=matrix(d.head,"get_worldToLocalMatrix");
                    RigMatrix eyes[]{matrix(d.eyes[0],"get_localToWorldMatrix"),matrix(d.eyes[1],"get_localToWorldMatrix")};
                    auto iris=[&](const char* name){return d.probes.count(name)?read(d.probes.at(name))*.01f:0.f;};
                    float shrink=iris("iris_001"),hide=iris("iris_002");
                    if(d.sekai.tracking)d.sekai.drive(
                        IrisDisplacement(head,d.faceBind,eyes[0],d.eyeBind[0],d.sekai.center[0]),
                        IrisDisplacement(head,d.faceBind,eyes[1],d.eyeBind[1],d.sekai.center[1]),d.eyeGain);
                    for(auto& p:d.planes){
                        auto move=IrisDisplacement(head,d.faceBind,eyes[p.side],d.eyeBind[p.side],p.center);
                        for(auto& c:move){
                            if(!std::isfinite(c)||std::abs(c)>.05f)throw std::runtime_error("Invalid eye displacement");
                            c=std::abs(c)<.00001f?0.f:c*d.eyeGain;
                        }
                        std::array<float,4> state{move[0],move[1],shrink,hide};
                        if(std::abs(state[0]-p.last[0])<.00001f&&std::abs(state[1]-p.last[1])<.00001f&&
                            shrink==p.last[2]&&hide==p.last[3])continue;
                        auto buf=handleTarget_(p.buffer),mesh=handleTarget_(p.mesh);
                        if(!buf||!mesh||arrayLength_(buf)!=p.uv.size())throw std::runtime_error("Eye UV buffer");
                        auto dst=static_cast<char*>(buf)+4*sizeof(void*);
                        for(auto base:p.uv){
                            auto value=p.sample(base,move,shrink,hide);
                            std::memcpy(dst,value.data(),sizeof(value));dst+=sizeof(value);
                        }
                        void* args[]{buf};Call(p.set,mesh,args);p.last=state;++d.uvWrites;
                    }
                }catch(...){d.planeError=true;Trace("External iris UV projection unavailable");}
                for(const auto& l:d.links){
                    if(d.speech.targets.count(l.role))continue;
                    d.current[l.role]=std::max({read(l.channel),read(l.alternate),read(l.secondary)});
                }
                d.speech.update(d.current,read);
                std::vector<int> sample;
                if(d.probeLips){
                    for(auto& [key,w]:d.current)if(auto n=LipTransition::role(key);n&&w>.01f){
                        sample.push_back(n);sample.push_back(int(std::round(w*100)));
                    }
                }
                LimitFaceGroups(d.current,d.liveFace);
                if(d.sekai.active)d.sekai.publish(d.current);
                d.lip.constrain(d.current);
                if(d.lip.spanMs>0||d.probeLips){
                    auto now=std::chrono::steady_clock::now();
                    float ms=d.lip.initialized?std::chrono::duration<float,std::milli>(now-d.lipTime).count():0;
                    d.lipTime=now;
                    d.lip.update(d.current,ms);
                    if(d.probeLips){
                        sample.insert(sample.begin(),{int(d.ticks),int(std::round(ms*100)),int(std::round(d.lip.before*1000)),int(std::round(d.lip.after*1000))});
                        if(d.lipRows.size()<480)d.lipRows.push_back(std::move(sample));
                        else{d.lipRows[d.lipCursor]=std::move(sample);d.lipCursor=(d.lipCursor+1)%480;}
                    }
                }
                for(auto& [key,v]:d.current){
                    d.peak[key]=std::max(d.peak[key],v);
                }
                for(auto& l:d.links){
                    auto v=d.current.at(l.role);if(std::abs(l.last-v)<.01f)continue;
                    void* renderer=handleTarget_(l.handle);if(!renderer)continue;
                    void* args[]{&l.target,&v};Call(d.write,renderer,args);
                    l.last=v;d.writes++;
                }
                // Use the final, smoothed visemes, never the raw carrier weights.
                if(d.teeth.renderer&&!d.teeth.failed)try{
                    const auto weights=ScspTeeth::weights(d.current);
                    for(int k=0;k<ScspTeeth::Count;++k){
                        float value=weights[k];
                        if(std::abs(value-d.teeth.last[k])<.001f&&value!=0.f)continue;
                        if(value==d.teeth.last[k])continue;
                        auto renderer=handleTarget_(d.teeth.renderer);
                        if(!renderer)break;
                        int index=d.teeth.first+k;
                        void* args[]{&index,&value};
                        Call(d.write,renderer,args);
                        d.teeth.last[k]=value;
                    }
                }catch(...){d.teeth.failed=true;Trace("External teeth adjustment unavailable");}
                for(auto& b:d.brows)if(!b.failed)try{
                    float weight=b.mix.update(d.current)*(100.f/SurfaceFit::BrowMix::range);
                    if(weight==b.last)continue;
                    if(auto renderer=handleTarget_(b.handle)){
                        void* args[]{&b.target,&weight};
                        Call(d.write,renderer,args);
                        b.last=weight;
                    }
                }catch(...){b.failed=true;Trace("External brow depth adjustment unavailable");}
                d.ticks++;
            }catch(...){d.failed=true;Trace("External face source no longer available");}
        }
        // SCSP grip, capture, face and material work above only uses sampled
        // transforms and renderer state. No pending solver output is read.
        // Join each stream before touching its arrays or managed mesh. Keep
        // skirt before hair for every actor, even on a failed solve. No
        // delayed publication across the render boundary or inspection.
        auto publish=[&](ExternalDriver& d,ContactBatch& jobs,auto& solver){
            {ContactTimer wait{wall};jobs.join();}
            ContactTimer total{d.costs.totalNs};
            ContactTimer timer{d.costs.publishNs};
            PublishCloth(solver);
        };
        // The SCSP import creates separate Mesh objects per carrier.
        // Use the wait for one actor to publish another actor's ready mesh.
        while(uploads.pending){
            ContactUploads::Item item;
            {ContactTimer wait{wall};item=uploads.next();}
            auto& p=pending[item.index];
            if(item.hair)publish(*p.driver,p.early->hair,p.driver->strands);
            else publish(*p.driver,p.early->skirt,p.driver->cloth);
        }
        // Shared main-thread waiting time. Count once, not per actor.
        for(auto& item:pending)if(item.driver){
            auto& costs=item.driver->costs;
            costs.batchNs+=wall;
            costs.recent.finish(costs.hairNs+costs.hairStageNs,costs.skirtNs+costs.skirtStageNs);
        }
        // All face weights and collision workers must be committed first,
        // including drivers with no facial channels.
        for(auto& item:pending)if(item.driver&&!item.driver->pmx.streams.empty())PublishPmx(*item.driver);
    }
#include "NativePmxPublish.inl"
    static std::string FaceRole(std::string name){
        auto sep=name.find_last_of(".|:");if(sep!=std::string::npos)name.erase(0,sep+1);
        for(auto& c:name)c=char(std::tolower((unsigned char)c));
        static const std::map<std::string,std::string> roles{
            {"a","mouth_024"},{"i","mouth_025"},{"u","mouth_021"},{"e","mouth_027"},{"o","mouth_023"},
            {"m_a","mouth_024"},{"m_i","mouth_025"},{"m_u","mouth_021"},{"m_e","mouth_027"},{"m_o","mouth_023"},
            {"eye_l_close","eye_001"},{"eye_r_close","eye_001"},{"e_metoji_l","eye_001"},{"e_metoji_r","eye_001"},
            {"eye_l_smile","eye_003"},{"eye_r_smile","eye_003"}
        };
        auto i=roles.find(name);return i!=roles.end()?i->second:name;
    }
