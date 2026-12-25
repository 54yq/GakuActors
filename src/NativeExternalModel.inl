    std::filesystem::path externalBundle;
    TranslatorFit::Reader translatorFit_;
    void* LoadLocalActorBundle(void* ab,const std::filesystem::path& path){
        if(auto open=Method(ab,"LoadFromFile",1,true,{0x0e})){
            auto u8=path.u8string();
            Pin file(*this,NewManagedString(reinterpret_cast<const char*>(u8.c_str())));
            void* args[]{file.Get()};return Call(open,nullptr,args);
        }
        // The player retains LoadFromFileAsync but strips its synchronous
        // equivalent. Use the retained synchronous byte-array overload.
        auto open=Method(ab,"LoadFromMemory",1,true,{0x1d});
        auto byte=Class("System","Byte");
        auto size=std::filesystem::file_size(path);
        if(!open||!byte||!size||size>256ull*1024*1024)
            throw std::runtime_error("Unsupported actor bundle size or missing LoadFromMemory");
        Pin buffer(*this,arrayNew_(byte,size));
        if(!buffer.Get())throw std::runtime_error("Actor bundle buffer");
        auto bytes=static_cast<char*>(buffer.Get())+4*sizeof(void*);
        if(!std::ifstream(path,std::ios::binary).read(bytes,static_cast<std::streamsize>(size)))
            throw std::runtime_error("Actor bundle read failed");
        void* args[]{buffer.Get()};return Call(open,nullptr,args);
    }
    // Run only for our own validated spawn, before its first visible frame.
    void ImportExternal(void* actor) {
        if(externalBundle.empty())return;
        std::error_code ec;
        if(!std::filesystem::is_regular_file(externalBundle,ec))return;
        void *bundle=nullptr,*model=nullptr;
        const void *unload=nullptr,*destroy=nullptr;
        std::vector<void*> hidden;
        try {
            auto require=[](auto p){if(!p)throw std::runtime_error("Unity external model API or object unavailable");return p;};
            auto* ab=require(Class("UnityEngine","AssetBundle"));
            auto* unity=require(Class("UnityEngine","Object"));
            auto* go=require(Class("UnityEngine","GameObject"));
            auto* skin=require(Class("UnityEngine","SkinnedMeshRenderer"));
            auto* transform=require(Call(On(actor,"get_transform"),actor));
            unload=require(Method(ab,"Unload",1,false,{2}));
            destroy=require(Method(unity,"Destroy",1,true,{0x12}));
            auto list=[&](void* owner,void* klass){
                Pin type(*this,require(typeObject_(classType_(klass))));
                bool all=true;void* args[]{type.Get(),&all};
                return require(Call(Method(objectClass_(owner),"GetComponentsInChildren",2,false,{0x12,2}),owner,args));
            };
            auto items=[&](void* array){
                auto n=arrayLength_(require(array));
                if(n>16384)throw std::runtime_error("External model array too large");
                auto p=reinterpret_cast<void**>(static_cast<char*>(array)+4*sizeof(void*));
                return std::vector<void*>(p,p+n);
            };
            Pin originals(*this,list(actor,require(Class("UnityEngine","Renderer"))));
            Pin nodes(*this,list(actor,require(Class("UnityEngine","Transform"))));
            std::unordered_map<std::string,void*> names;
            for(auto node:items(nodes.Get())){
                auto key=Text(require(node),"get_name");
                if(!names.emplace(key,node).second)names[key]=nullptr;
            }
            bundle=require(LoadLocalActorBundle(ab,externalBundle));
            Pin loaded(*this,bundle);
            Pin name(*this,require(NewManagedString("actor")));
            Pin type(*this,require(typeObject_(classType_(go))));
            void* loadArgs[]{name.Get(),type.Get()};
            Pin prefab(*this,require(Call(Method(ab,"LoadAsset",2,false,{0x0e,0x12}),bundle,loadArgs)));
            if(Bool(prefab.Get(),"get_activeSelf"))throw std::runtime_error("External prefab must be inactive");
            bool no=false,yes=true;
            void* cloneArgs[]{prefab.Get(),transform,&no};
            model=require(Call(Method(unity,"Instantiate",3,true,{0x12,0x12,2}),nullptr,cloneArgs));
            Pin instance(*this,model);
            Pin renderers(*this,list(model,skin));
            auto meshes=items(renderers.Get());
            if(meshes.empty())throw std::runtime_error("No skinned meshes");
            auto resolve=[&](void* bone){
                auto key=Text(require(bone),"get_name");
                if(key.rfind("GA_Bone_",0)!=0 || key.size()==8)
                    throw std::runtime_error("Expected ActorsBundleBuilder bone proxy");
                key.erase(0,8);
                auto it=names.find(key);
                if(it==names.end()||!it->second)throw std::runtime_error("Missing or ambiguous bone: "+key);
                return it->second;
            };
            for(auto r:meshes){
                require(r);
                Pin bones(*this,require(Call(On(r,"get_bones"),r)));
                auto source=items(bones.Get());
                if(source.empty())throw std::runtime_error("Empty skin");
                auto set=require(Method(objectClass_(bones.Get()),"SetValue",2,false,{0x1c,8}));
                int index=0;
                for(auto b:source){
                    void* args[]{resolve(b),&index};Call(set,bones.Get(),args);++index;
                }
                void* args[]{bones.Get()};Call(On(r,"set_bones",1),r,args);
                void* root[]{transform};Call(On(r,"set_rootBone",1),r,root);
                void* on[]{&yes};Call(On(r,"set_updateWhenOffscreen",1),r,on);
            }
            void* keep[]{&no};Call(unload,bundle,keep);bundle=nullptr;
            void* on[]{&yes};
            for(auto r:items(originals.Get())){
                if(Bool(require(r),"get_enabled")){
                    hidden.push_back(r);void* hide[]{&no};Call(On(r,"set_enabled",1),r,hide);
                }
            }
            Call(On(model,"SetActive",1),model,on);
            notice="外部模型已绑定原生骨骼，网格数 "+std::to_string(meshes.size());
        }catch(const std::exception& e){
            bool off=true;void* args[]{&off};
            for(auto r:hidden)try{Call(On(r,"set_enabled",1),r,args);}catch(...){Trace("External renderer restore failed");}
            if(model)try{void* obj[]{model};Call(destroy,nullptr,obj);}catch(...){Trace("External model cleanup failed");}
            if(bundle)try{bool release=true;void* drop[]{&release};Call(unload,bundle,drop);}catch(...){Trace("External bundle cleanup failed");}
            notice=std::string("外部模型导入失败：")+e.what();
        }
        Trace(notice.c_str());
    }
