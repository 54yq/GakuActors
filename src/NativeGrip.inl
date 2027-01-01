// Included in NativeApi. A Stage prop can be a sibling of the actor.
// Validate the constraint's actual source hierarchy before using its weights.
struct GripDriver {
    struct Link { void* renderer; int index,side; };
    std::vector<Link> links;
    void *owner{},*source{},*type{};
    const void *write{},*read{},*childOf{},*alive{},*world{},*inverse{};
    struct Sample {RigPoint p,base;float extra;RigWeight skin;};
    struct Joint {void* bone{};RigMatrix bind{},pose{};bool ready{};};
    std::map<int,Joint> joints;
    std::array<std::vector<Sample>,GripChannels::count-2> tips;
    const void *bones[4]{},*weights[4]{};
    GripChannels::Values current{},actual{};
    std::chrono::steady_clock::time_point nextScan{};
    unsigned writes{},errors{};
    unsigned sourceErrors{},poseErrors{},writeErrors{};
    bool retryWrite{};
    unsigned ticks{},left{},right{},shared{},released{};
};
void ClearGripSource(GripDriver& g){
    if(g.source)freeHandle_(g.source);
    g.source=nullptr;
}
bool GripAlive(const GripDriver& g,void* target){
    if(!target||!g.alive)return target!=nullptr;
    void* object[]{target};
    auto live=Call(g.alive,nullptr,object);
    return live&&*static_cast<bool*>(unbox_(live));
}
bool ReadGrip(GripDriver& g,void* constraint,GripChannels::Mix& out){
    if(!GripAlive(g,constraint))return false;
    if(!Bool(GameObject(constraint),"get_activeInHierarchy"))return false;
    void* owner=handleTarget_(g.owner);
    if(!GripAlive(g,owner))return false;
    void* args[]{owner};
    bool found=false;
    static_assert(sizeof(g.bones)==sizeof(g.weights));
    for(size_t i=0;i<std::size(g.bones);++i){
        if(!g.bones[i]||!g.weights[i])continue;
        auto tr=fieldValue_(g.bones[i],constraint);
        // Stage can destroy a source transform before clearing the field.
        if(!GripAlive(g,tr))continue;
        auto key=Text(tr,"get_name");
        int side=(key=="LeftHand1_I"||key=="LeftHand")?0:
                 (key=="RightHand1_I"||key=="RightHand")?1:-1;
        if(side<0)continue;
        auto child=Call(g.childOf,tr,args);
        if(!child||!*static_cast<bool*>(unbox_(child)))continue;
        auto value=fieldValue_(g.weights[i],constraint);
        uint32_t align{};
        if(!value||valueSize_(objectClass_(value),&align)!=sizeof(RigPoint))continue;
        // Native constraint components are translation, rotation and scale.
        out[side]+=*static_cast<float*>(unbox_(value));
        found=true;
    }
    return found;
}
RigMatrix GripMatrix(const void* method,void* tr){
    auto box=Call(method,tr);
    uint32_t align{};
    RigMatrix m{};
    if(!box||valueSize_(objectClass_(box),&align)!=sizeof(m))throw std::runtime_error("Grip transform");
    std::memcpy(m.data(),unbox_(box),sizeof(m));return m;
}
std::optional<RigMatrix> GripInverse(GripDriver& g){
    auto constraint=handleTarget_(g.source);
    if(!constraint)return std::nullopt;
    auto tr=Call(On(constraint,"get_transform"),constraint);
    if(!tr)return std::nullopt;
    return GripMatrix(g.inverse,tr);
}
std::optional<RigMatrix> GripFrame(GripDriver& g,GripChannels::Mix weights){
    if(!g.source||!g.world||!g.inverse||!g.owner||!(weights[0]>0||weights[1]>0))return std::nullopt;
    try{
        auto inverse=GripInverse(g);
        auto root=handleTarget_(g.owner);
        if(inverse&&root)return ExternalCloth::compose(*inverse,GripMatrix(g.world,root));
    }catch(...){
        if(!g.poseErrors++)Trace("PMX grip frame unavailable");
        ++g.errors;
    }
    return std::nullopt;
}
void LimitGrip(GripDriver& g,GripChannels::Values& mix){
    if(!g.source||!g.world||!g.inverse)return;
    auto transform=[](const RigMatrix& m,RigPoint p){
        RigPoint v{};
        for(int c=0;c<3;++c)v[c]=m[c]*p[0]+m[c+4]*p[1]+m[c+8]*p[2]+m[c+12];
        return v;
    };
    RigMatrix inv{};bool loaded=false;
    for(auto& [id,joint]:g.joints)joint.ready=false;
    for(size_t i=0;i<g.tips.size();++i){
        auto& tip=g.tips[i];
        float weight=mix[i%2]*.01f;
        if(tip.empty()||weight<=0)continue;
        if(!loaded){
            auto frame=GripInverse(g);if(!frame)return;
            inv=*frame;loaded=true;
        }
        float fraction=1;
        for(auto& s:tip){
            auto p=s.p;
            for(int c=0;c<3;++c)p[c]+=s.base[c]*weight;
            auto q=p;q[1]+=s.extra*weight;
            RigPoint a{},b{};
            for(int k=0;k<4;++k)if(s.skin.weight[k]>0){
                auto& joint=g.joints.at(s.skin.index[k]);
                if(!joint.ready){
                    auto tr=handleTarget_(joint.bone);
                    if(!tr)return;
                    joint.pose=GripMatrix(g.world,tr);joint.ready=true;
                }
                auto u=transform(joint.pose,transform(joint.bind,p));
                auto v=transform(joint.pose,transform(joint.bind,q));
                for(int c=0;c<3;++c){a[c]+=s.skin.weight[k]*u[c];b[c]+=s.skin.weight[k]*v[c];}
            }
            fraction=std::min(fraction,GripChannels::travel(transform(inv,a),transform(inv,b)));
            if(fraction==0)break;
        }
        mix[i+2]=mix[i%2]*fraction;
    }
}
GripChannels::Discovery::Time nextGripDiscovery_{};
std::optional<GripChannels::Mix> SampleGrip(GripDriver& g,const GripChannels::Discovery& discovery,
                                          std::optional<std::vector<void*>>& constraints,bool poseGrip){
    // Source PMX applies the same handoff to its pose, without blend shapes.
    if((!poseGrip&&(g.links.empty()||!g.write))||!g.type||!g.owner||!g.childOf||!fieldValue_)return std::nullopt;
    GripChannels::Mix raw{};
    try{
        const bool lost=g.source&&!ReadGrip(g,handleTarget_(g.source),raw);
        if(lost)ClearGripSource(g);
        if(!g.source&&discovery.due(g.nextScan,lost)){
            if(!constraints)constraints=Objects(g.type);
            for(auto constraint:*constraints){
                if(!GripAlive(g,constraint))continue;
                if(Text(constraint,"get_name")!="Prop_Microphone")continue;
                GripChannels::Mix candidate{};
                if(!ReadGrip(g,constraint,candidate))continue;
                g.source=newHandle_(constraint,false);
                raw=candidate;
                break;
            }
        }
    }catch(const std::exception& e){
        if(!g.sourceErrors++)Trace((std::string("Grip source: ")+e.what()).c_str());
        ClearGripSource(g);++g.errors;
    }catch(...){
        ClearGripSource(g);++g.sourceErrors;++g.errors;
    }
    auto base=GripChannels::resolve(raw,g.source!=nullptr);
    ++g.ticks;
    if(base[0]>0&&base[1]>0)++g.shared;
    else if(base[0]>0)++g.left;
    else if(base[1]>0)++g.right;
    else ++g.released;
    return base;
}
void TickGrip(GripDriver& g,GripChannels::Mix base){
    if(g.links.empty()||!g.write)return;
    GripChannels::Values mix{base[0],base[1]};
    for(auto& link:g.links)if(link.side>=2)mix[link.side]=base[link.side%2];
    try{LimitGrip(g,mix);}
    catch(const std::exception& e){
        if(!g.poseErrors++)Trace((std::string("Grip pose: ")+e.what()).c_str());
        ++g.errors;
    }catch(...){++g.poseErrors;++g.errors;}
    if(mix==g.current&&!g.retryWrite)return;
    // If a renderer failed halfway through a batch, the next target may
    // equal the old one (e.g. a release). Reapply it to every renderer.
    g.retryWrite=true;
    try{
        for(auto& link:g.links){
            auto renderer=handleTarget_(link.renderer);
            if(!renderer)throw std::runtime_error("Grip renderer unavailable");
            void* args[]{&link.index,&mix[link.side]};
            Call(g.write,renderer,args);++g.writes;
            if(g.read){
                auto value=Call(g.read,renderer,args);
                if(!value)throw std::runtime_error("Grip readback");
                g.actual[link.side]=*static_cast<float*>(unbox_(value));
                if(!(std::abs(g.actual[link.side]-mix[link.side])<=.001f))
                    throw std::runtime_error("Grip weight mismatch");
            }
        }
        g.current=mix;
        g.retryWrite=false;
    }catch(const std::exception& e){
        if(!g.writeErrors++)Trace((std::string("Grip write: ")+e.what()).c_str());
        ++g.errors;
    }catch(...){++g.writeErrors;++g.errors;}
}
