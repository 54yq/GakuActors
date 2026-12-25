// Optional diagnostics. Only pre-created per-card folders enable acquisition.
// Write geometry once, then one set of world transforms per Unity frame.
struct RigCapture {
    std::filesystem::path folder;
    std::vector<void*> transforms;
    const void *matrix{},*frame{};
    int last=-1;
    unsigned count=0,poll=0;
    std::ofstream output,view;
    const void *mainCamera{},*worldToCamera{},*projection{};
};
void SampleCapture(RigCapture& c){
    if(!c.frame)return;
    try {
        if(!(c.poll++%12)){
            if(!std::filesystem::exists(c.folder/"record")){
                if(c.output.is_open())c.output.close();
                if(c.view.is_open())c.view.close();
                return;
            }
            if(!c.output.is_open()){
                c.output.open(c.folder/"frames.bin",std::ios::binary|std::ios::app);
                if(!c.output)throw std::runtime_error("open");
            }
        }
        if(!c.output.is_open())return;
        auto box=Call(c.frame);
        if(!box)throw std::runtime_error("clock");
        int frame=*static_cast<int*>(unbox_(box));
        if(c.last==frame)return;
        c.last=frame;
        auto now=std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        c.output.write(reinterpret_cast<const char*>(&frame),4);
        c.output.write(reinterpret_cast<const char*>(&now),8);
        for(auto h:c.transforms){
            auto t=handleTarget_(h);
            auto value=t?Call(c.matrix,t):nullptr;
            if(!value)throw std::runtime_error("lost bone");
            c.output.write(static_cast<const char*>(unbox_(value)),sizeof(RigMatrix));
        }
        // Optional companion stream. Never change the mesh or frame ABI.
        if(c.mainCamera)try {
            Pin camera(*this,Call(c.mainCamera));
            if(camera.Get()){
                RigMatrix matrices[2];
                for(int j=0;j<2;j++){
                    auto boxed=Call(j?c.projection:c.worldToCamera,camera.Get());
                    if(!boxed)throw std::runtime_error("Camera matrix");
                    std::memcpy(matrices[j].data(),unbox_(boxed),sizeof(RigMatrix));
                }
                if(!c.view.is_open())c.view.open(c.folder/"view.bin",std::ios::binary|std::ios::app);
                c.view.write(reinterpret_cast<const char*>(&frame),sizeof(frame));
                c.view.write(reinterpret_cast<const char*>(matrices),sizeof(matrices));
                if(!c.view)throw std::runtime_error("Camera stream");
            }
        }catch(...){c.mainCamera=nullptr;Trace("Camera capture stopped");}
        if(!(++c.count%60))c.output.flush();
        if(!c.output||c.count>=48000)throw std::runtime_error("capture limit");
    }catch(...){c.frame=nullptr;c.output.close();Trace("Rig capture stopped");}
}
