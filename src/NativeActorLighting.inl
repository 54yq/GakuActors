    // The pass consumes a read-only list synchronously. Keep our own list,
    // never the camera's list. Do not hold references to actors between calls.
    struct LightingBridge {
        void* list{};
        const void *index{},*add{},*clear{};
        void (*write)(void*,const void*,void*){};
        bool busy{};
        std::vector<ActorLighting::Receiver> receivers;
    } actorLighting;
    bool NeedsLightSlots()const{
        for(const auto& a:owned_)if(a.identity.index>=ActorLighting::Slots&&
            externalDrivers_.contains(a.identity.instance))return true;
        return false;
    }
    void* ActorLightingAddress(){
        auto& b=actorLighting;
        if(!nestedTypes_||!fieldFlags_||!fieldValue_||!objectNew_||!Export(b.write,"il2cpp_field_set_value"))return nullptr;
        auto* actor=Class("VL.Core","VLActorController");
        auto* feature=Class("Campus.Common","CampusActorRendererFeature");
        if(!actor||!feature)return nullptr;
        b.index=FindField(actor,"_index");
        if(!b.index||(fieldFlags_(b.index)&0x70)||typeCode_(fieldType_(b.index))!=8)return nullptr;
        void* it=nullptr;
        while(void* nested=nestedTypes_(feature,&it)){
            if(std::strcmp(className_(nested),"CampusActorRenderPass"))continue;
            auto fn=Method(nested,"SetupActorLighting",5);
            if(!fn||typeCode_(result_(fn))!=1||byRef_(param_(fn,0))||byRef_(param_(fn,1))||byRef_(param_(fn,2))||
               TypeName(param_(fn,0))!="VL.Rendering.VLSRPRenderer"||
               TypeName(param_(fn,1))!="System.Collections.Generic.IReadOnlyList<VL.IVLActorController>"||
               TypeName(param_(fn,2))!="Unity.Collections.NativeArray<UnityEngine.Rendering.VisibleLight>")return nullptr;
            for(int i:{3,4})if(!byRef_(param_(fn,i))||typeCode_(param_(fn,i))!=2)return nullptr;
            return *static_cast<void* const*>(fn);
        }
        return nullptr;
    }
    void ReleaseLightList(){
        auto& b=actorLighting;
        if(b.list)freeHandle_(b.list);
        b.list=nullptr;b.receivers.clear();
    }
    bool LightReceiverVisible(const ExternalDriver& d){
        for(const auto& part:d.shading){
            auto r=handleTarget_(part.target);
            if(r&&Bool(r,"get_enabled")&&Bool(GameObject(r),"get_activeInHierarchy"))return true;
        }
        return false;
    }
    template<class Invoke> void RunActorLights(void* list,Invoke run){
        auto& b=actorLighting;
        if(b.busy||!NeedsLightSlots())return;
        struct Guard {
            NativeApi& api;
            ~Guard(){api.actorLighting.busy=false;}
        } guard{*this};
        b.busy=true;
        auto actors=Items(list);
        if(actors.empty()||actors.size()!=static_cast<size_t>(Int(list,"get_Count")))return;
        auto& rows=b.receivers;rows.clear();
        bool visibleOverflow=false;
        for(auto a:actors){
            int idx=Int(a,"get_index");
            auto found=externalDrivers_.find(Int(a,"GetInstanceID"));
            bool external=found!=externalDrivers_.end();
            bool visible=true;
            if(idx>=ActorLighting::Slots){
                if(!external||!found->second.lightKey||!found->second.setLightIndex)return;
                auto value=fieldValue_(b.index,a);
                if(!value||*static_cast<int*>(unbox_(value))!=idx)return;
                visible=LightReceiverVisible(found->second);
                visibleOverflow|=visible;
            }
            rows.push_back({idx,external,visible});
        }
        if(visibleOverflow&&actors.size()>ActorLighting::Slots){
            for(size_t i=0;i<actors.size();++i)if(rows[i].external&&rows[i].index<ActorLighting::Slots)
                rows[i].visible=LightReceiverVisible(externalDrivers_.at(Int(actors[i],"GetInstanceID")));
        }
        if(!ActorLighting::Plan(rows))return;
        auto cls=objectClass_(list);
        if(!b.list){
            if(ClassName(cls)!="System.Collections.Generic.List`1")return;
            auto ctor=Method(cls,".ctor",0);
            b.clear=Method(cls,"Clear",0);b.add=Method(cls,"Add",1);
            if(!ctor||!b.clear||!b.add)return;
            Pin copy(*this,objectNew_(cls));if(!copy.Get())return;
            Call(ctor,copy.Get());
            b.list=newHandle_(copy.Get(),false);
        }
        void* copy=b.list?handleTarget_(b.list):nullptr;
        if(!copy||objectClass_(copy)!=cls)return;
        try{
            for(size_t i=0;i<actors.size();++i)if(rows[i].slot>=0){
                void* arg[]{actors[i]};Call(b.add,copy,arg);
            }
            // The native pass writes by controller index. The imported
            // materials read by _ActorIndex. Keep the two sides paired,
            // including cameras whose only receiver is a high-slot import.
            for(size_t i=0;i<actors.size();++i){
                auto& row=rows[i];
                if(row.index<ActorLighting::Slots||!row.visible)continue;
                auto& d=externalDrivers_.at(Int(actors[i],"GetInstanceID"));
                int target=row.slot<0?row.index:row.slot;
                if(target==d.lightSlot)continue;
                float value=static_cast<float>(target);
                void* args[]{handleTarget_(d.lightKey),&value};
                if(!args[0])throw std::runtime_error("Released actor lighting key");
                for(auto h:d.lightMaterials)if(auto mat=handleTarget_(h))Call(d.setLightIndex,mat,args);
                d.lightSlot=target;++d.lightAssignments;
            }
            ActorLighting::WithSlots(rows,[&](size_t i,int index) noexcept {
                b.write(actors[i],b.index,&index);
            },[&]{run(copy);});
            Call(b.clear,copy);
        }catch(...){ReleaseLightList();throw;}
    }
