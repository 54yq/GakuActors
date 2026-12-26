void PublishPmx(ExternalDriver& d){
    auto& p=d.pmx;
    if(p.failed)return;
    try{
        using V=RigPoint;
        using T=ExternalCloth::Panel::T;
        auto frame=p.skin.motion(p.stage,p.palette);
        for(auto& [id,s]:p.streams){
            auto& part=s.part;
            auto mesh=handleTarget_(s.mesh),renderer=handleTarget_(s.renderer);
            if(!mesh||!renderer)throw std::runtime_error("PMX renderer lost");
            std::map<std::string,float> shapes;
            for(int k=0;k<int(part.channels.size());++k){
                void* args[]{&k};
                auto value=Call(s.readShape,renderer,args);
                if(!value)throw std::runtime_error("PMX face read");
                float amount=*static_cast<float*>(unbox_(value));
                if(!std::isfinite(amount))throw std::runtime_error("PMX face weight");
                if(amount)shapes.emplace(part.channels[k],amount/100.f);
            }
            auto buffer=[&](void* handle){
                if(!handle)return static_cast<char*>(nullptr);
                auto a=handleTarget_(handle);
                if(!a||arrayLength_(a)!=part.source.size())throw std::runtime_error("PMX stream size");
                return static_cast<char*>(a)+4*sizeof(void*);
            };
            auto vertices=reinterpret_cast<V*>(buffer(s.vertices));
            auto normals=reinterpret_cast<V*>(buffer(s.normals));
            auto tangents=reinterpret_cast<T*>(buffer(s.tangents));
            if(!vertices)throw std::runtime_error("Missing PMX stream");
            if(normals)std::copy(part.normals.begin(),part.normals.end(),normals);
            if(tangents)std::copy(part.tangents.begin(),part.tangents.end(),tangents);
            auto contact=[&](auto& solver){
                if(solver.used.empty())return false;
                auto& panel=solver.parts.at(part.index);
                if(panel.links.empty()||!panel.mesh||handleTarget_(panel.mesh)!=mesh)return false;
                // A failed worker restores the authored mesh just as the
                // standard cloth publisher does. Body animation must continue.
                if(solver.failed){s.offsets.clear();return true;}
                s.offsets.resize(part.source.size());
                for(auto [j,k]:panel.links)s.offsets.at(j)=solver.offset.at(k);
                if(normals&&!panel.stagedNormals.empty())panel.copyFrames(normals,tangents);
                return true;
            };
            if(!contact(d.strands)&&!contact(d.cloth))contact(d.tensile);
            p.skin.draw(part,frame,p.palette,p.stage.hips,shapes,s.offsets,vertices,normals,tangents);
            auto write=[&](const void* method,void* handle){
                if(!handle)return;
                void* args[]{handleTarget_(handle)};Call(method,mesh,args);
            };
            write(s.setPoints,s.vertices);
            write(s.setNormals,s.normals);
            write(s.setTangents,s.tangents);
        }
    }catch(const std::exception& ex){
        p.failed=true;p.error=ex.what();Trace("PMX BDEF update stopped");Trace(p.error.c_str());
    }catch(...){p.failed=true;p.error="PMX BDEF update failed";Trace(p.error.c_str());}
}
