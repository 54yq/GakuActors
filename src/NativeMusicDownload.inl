// Octo resource-only downloads and MP3 cache deletion.
bool MusicBool(const void* method, void* owner=nullptr, void** args=nullptr) {
    if(!method || typeCode_(result_(method))!=2)
        throw std::runtime_error("Octo 缓存接口签名不兼容");
    Pin boxed(*this,Call(method,owner,args));
    if(!boxed.Get() || ClassName(objectClass_(boxed.Get()))!="System.Boolean")
        throw std::runtime_error("Octo 缓存接口没有返回布尔值");
    return *static_cast<const uint8_t*>(unbox_(boxed.Get()))!=0;
}

bool MusicDownloadReady() {
    const auto octo=Class("Octo","OctoManager");
    return Ready()&&MusicBool(Method(octo,"get_IsSetupped",0,true));
}

void StopMusicDownload() {
    if(musicDownload_.handle)freeHandle_(musicDownload_.handle);
    musicDownload_={};
}

bool ConfirmMusicResources(const std::vector<std::string>& names, bool markUsed) {
    const auto octo=Class("Octo","OctoManager");
    Pin caching(*this,Call(Method(octo,"get_Caching",0,true)));
    if(!caching.Get())throw std::runtime_error("Octo 缓存尚未初始化");
    const auto klass=objectClass_(caching.Get());
    const auto latest=Method(klass,"IsLatestResourceCached",1,false,{0x0e});
    const auto mark=Method(klass,"MarkResourceAsUsed",1,false,{0x0e});
    for(const auto& name:names){
        Pin key(*this,stringNew_(name.c_str()));void* args[]{key.Get()};
        if(!MusicBool(latest,caching.Get(),args))return false;
        if(markUsed)MusicBool(mark,caching.Get(),args);
    }
    return true;
}

void DeleteMusicMp3(const std::string& song) {
    if(!song.ends_with(".mp3"))throw std::runtime_error("只能在这里删除 MP3 缓存");
    const auto octo=Class("Octo","OctoManager");
    const auto exists=Method(octo,"IsResourceExists",1,true,{0x0e});
    const auto remove=Method(octo,"DeleteResourceCache",1,true,{0x0e});
    Pin key(*this,stringNew_(song.c_str()));void* args[]{key.Get()};
    if(!MusicBool(exists,nullptr,args))throw std::runtime_error("游戏清单未收录所选 MP3");
    if(!MusicBool(remove,nullptr,args)||ConfirmMusicResources({song},false))
        throw std::runtime_error("游戏未能删除所选 MP3 缓存");
}

bool BeginMusicDownload(const std::string& song) {
    if(musicDownload_.handle)throw std::runtime_error("已有原生音频下载进行中");
    const auto octo=Class("Octo","OctoManager");
    const auto exists=Method(octo,"IsResourceExists",1,true,{0x0e});
    auto known=[&](const std::string& name){
        Pin key(*this,stringNew_(name.c_str()));void* args[]{key.Get()};
        return MusicBool(exists,nullptr,args);
    };
    if(!known(song))throw std::runtime_error("当前游戏 Octo 清单未收录所选音频");
    std::vector<std::string> names{song};
    if(song.ends_with(".awb")){
        const auto acb=song.substr(0,song.size()-4)+".acb";
        if(known(acb))names.insert(names.begin(),acb);
    }
    if(ConfirmMusicResources(names,true))return true;

    const auto factory=Class("Octo","BulkDownloaderFactory");
    const auto create=Method(factory,"CreateResource",1,true,{2});
    if(!create||TypeName(result_(create))!="Octo.IBulkDownloader")
        throw std::runtime_error("Octo 原生下载器工厂签名不兼容");
    // Explicitly prohibit automatic cache eviction by this bulk download.
    uint8_t no=0;void* settings[]{&no};
    Pin downloader(*this,Call(create,nullptr,settings));
    if(!downloader.Get())throw std::runtime_error("Octo 没有创建音频下载任务");
    const auto klass=objectClass_(downloader.Get());
    const auto add=Method(klass,"Add",2,false,{0x0e,2});
    const auto start=Method(klass,"DownloadAll",0);
    const auto skip=Method(klass,"RemoveLatestCached",0);
    if(!start||typeCode_(result_(start))!=1||!skip||typeCode_(result_(skip))!=1)
        throw std::runtime_error("Octo 音频下载签名不兼容");
    for(const auto& name:names){
        if(ConfirmMusicResources({name},true))continue;
        Pin key(*this,stringNew_(name.c_str()));void* args[]{key.Get(),&no};
        if(!MusicBool(add,downloader.Get(),args))throw std::runtime_error("Octo 拒收音频资源："+name);
    }
    Call(skip,downloader.Get());
    musicDownload_.handle=newHandle_(downloader.Get(),false);
    if(!musicDownload_.handle)throw std::runtime_error("无法保留 Octo 下载任务");
    musicDownload_.names=std::move(names);
    Call(start,downloader.Get());
    return false;
}

bool PollMusicDownload() {
    const auto downloader=musicDownload_.handle?handleTarget_(musicDownload_.handle):nullptr;
    if(!downloader)throw std::runtime_error("Octo 音频下载任务已失效");
    if(!MusicBool(On(downloader,"get_IsTaskCompleted"),downloader))return false;
    if(MusicBool(On(downloader,"get_IsError"),downloader))
        throw std::runtime_error("游戏 Octo 下载失败，请检查游戏网络或磁盘空间");
    if(!ConfirmMusicResources(musicDownload_.names,true))return false;
    StopMusicDownload();
    return true;
}
