#pragma once
#include "ExternalFbx.hpp"
#include "PmxAdaptation.hpp"
#include "PmxLighting.hpp"
#include "PmxGrant.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <codecvt>
#include <locale>

// Independent PMX 2.0/2.1 reader. Produces the same expanded triangle layout
// as ExternalRig expects. No VMD, cached animation or game-specific FBX rules.
namespace GakuActors::pmx_model {
namespace fs=std::filesystem;
struct Reader {
    std::vector<char> buf;
    size_t pos{};
    bool utf8{};
    explicit Reader(const fs::path& path){
        auto size=fs::file_size(path);
        if(size<17||size>128*1024*1024)throw std::runtime_error("PMX 文件大小异常");
        buf.resize(size);
        if(!std::ifstream(path,std::ios::binary).read(buf.data(),size))throw std::runtime_error("无法读取 PMX");
    }
    const char* take(size_t n){
        if(n>buf.size()-pos)throw std::runtime_error("PMX 数据不完整");
        auto p=buf.data()+pos;pos+=n;return p;
    }
    template<typename T> T get(){T v;std::memcpy(&v,take(sizeof(v)),sizeof(v));return v;}
    int byte(){return get<uint8_t>();}
    int count(int limit=1000000){int n=get<int>();if(n<0||n>limit)throw std::runtime_error("PMX 记录数量异常");return n;}
    int index(int width,bool vertex=false){
        if(width==1)return vertex?byte():get<int8_t>();
        if(width==2)return vertex?get<uint16_t>():get<int16_t>();
        return get<int>();
    }
    float value(){auto f=get<float>();if(!std::isfinite(f)||std::abs(f)>100000)throw std::runtime_error("PMX 数值异常");return f;}
    RigPoint point(float scale=.1f,std::vector<RigPoint>* original=nullptr){
        RigPoint p{value(),value(),value()};
        if(original)original->push_back(p);
        for(float& x:p)x*=scale;
        return p;
    }
    std::string str(){
        int len=count(1024*1024);auto p=take(len);
        if(!utf8&&len%2)throw std::runtime_error("PMX 字符串长度异常");
        std::wstring_convert<std::codecvt_utf8_utf16<char16_t>,char16_t> codec;
        std::u16string t;
        if(utf8)t=codec.from_bytes(p,p+len);
        else{t.resize(len/2);if(len)std::memcpy(t.data(),p,len);}
        if(t.find(char16_t{})!=t.npos)throw std::runtime_error("PMX 字符串包含空字符");
        return codec.to_bytes(t);
    }
};
inline std::string role(std::string name,int id){
    static const std::map<std::string,std::string> mid={{"下半身","Hips"},{"上半身","Spine"},{"上半身2","Spine1"},{"上半身２","Spine1"},{"首","Neck"},{"頭","Head"}};
    if(mid.count(name))return mid.at(name);
    for(auto prefix:{"左","右"})if(name.starts_with(prefix)){
        std::string side=std::string(prefix)=="左"?"Left":"Right",n=name.substr(std::strlen(prefix));
        static const std::map<std::string,std::string> limbs={{"肩","Shoulder"},{"腕","Arm"},{"ひじ","ForeArm"},{"肘","ForeArm"},{"手首","Hand"},{"足","UpLeg"},{"ひざ","Leg"},{"膝","Leg"},{"足首","Foot"},{"つま先","ToeBase"},{"爪先","ToeBase"},{"足先EX","ToeBase"},{"腕捩","Arm_Roll_H"},{"手捩","ForeArm_Roll_H"}};
        if(limbs.count(n))return side+limbs.at(n);
        for(auto twist:{"腕捩","手捩","腕捻","手捻"}){
            if(!n.starts_with(twist))continue;
            auto suffix=n.substr(std::strlen(twist));
            if(suffix.empty()||suffix=="1"||suffix=="2"||suffix=="3"||suffix=="１"||suffix=="２"||suffix=="３")
                return side+(n.starts_with("腕")?"Arm_Roll_H":"ForeArm_Roll_H");
        }
        for(auto k:{"足","ひざ","足首"})if(n==std::string(k)+"D")return side+limbs.at(k);
        for(auto [jp,en]:{std::pair{"親指","Thumb"},{"人指","Index"},{"人差指","Index"},{"中指","Middle"},{"薬指","Ring"},{"小指","Pinky"}})
            for(int i=0;i<4;++i)if(n==std::string(jp)+std::vector<std::string>{"０","１","２","３"}[i]||n==std::string(jp)+std::to_string(i))
                return side+"Hand"+en+std::to_string(i+(std::string(en)=="Thumb"));
    }
    if(containsAny(name,{"髪","ヘア","前发","后发","发束","髮","头发"}))return "hair_pmx_"+std::to_string(id);
    if(containsAny(name,{"スカート","裙摆","裙子","裙骨","裙襬"}))return "skirt_pmx_"+std::to_string(id);
    return name;
}
inline fs::path texturePath(const fs::path& root,const std::string& raw){
    auto rel=fs::u8path(raw);
    if(rel.has_root_path()||raw.find(':')!=raw.npos)throw std::runtime_error("PMX 贴图必须使用相对路径");
    auto normalized=rel.lexically_normal();
    if(normalized.empty()||*normalized.begin()==L"..")throw std::runtime_error("PMX 贴图越出模型目录");
    std::error_code ec;
    auto file=fs::canonical(root/normalized,ec);
    // Some exporters store only an atlas stem. Never guess between variants.
    if(ec==std::errc::no_such_file_or_directory&&!normalized.has_parent_path()&&
       !normalized.has_extension()&&normalized!=L"."){
        fs::path match;
        for(auto dir:{L"",L"Tex",L"Textures"})for(auto ext:{L".png",L".jpg",L".jpeg"}){
            std::error_code error;
            auto candidate=fs::canonical(root/dir/(normalized.wstring()+ext),error);
            if(error)continue;
            auto relative=candidate.lexically_relative(root);
            if(relative.empty()||*relative.begin()==L".."||!fs::is_regular_file(candidate))continue;
            if(!match.empty()&&match!=candidate)throw std::runtime_error("PMX 贴图名称不唯一："+raw);
            match=candidate;
        }
        if(!match.empty()){file=match;ec.clear();}
    }
    auto local=file.lexically_relative(root);
    if(ec||local.empty()||*local.begin()==L".."||!fs::is_regular_file(file)||fs::file_size(file)>32*1024*1024)
        throw std::runtime_error("贴图缺失、越界或超过 32 MB："+raw);
    auto ext=file.extension().wstring();
    if(_wcsicmp(ext.c_str(),L".png")&&_wcsicmp(ext.c_str(),L".jpg")&&_wcsicmp(ext.c_str(),L".jpeg"))
        throw std::runtime_error("请将贴图转换为 PNG 或 JPG："+raw);
    return file;
}
struct TextureBudget {
    std::set<fs::path> files;
    size_t bytes{};
    void account(const fs::path& file){
        if(files.insert(file).second)bytes+=fs::file_size(file);
        if(bytes>192*1024*1024)throw std::runtime_error("贴图总量超过限制");
    }
};
// Some exporters share a numbered body atlas between the throat, bare
// limbs and gloves. Isolate only whole components with direct neck weights.
// Work on original indices so UVs, winding and all morphs expand together.
inline bool numberedBody(const ExternalPart& part){
    if(part.pmxSurface!=Surface::Body||part.diffuse[3]<.999f||part.texture.empty())return false;
    auto texture=part.texture.stem().u8string();
    auto stem=folded(std::string(texture.begin(),texture.end()));
    for(auto n:{folded(part.authoredName),folded(part.pmxEnglish)}){
        auto at=n.rfind("_body_");
        if(at==n.npos||at+6==n.size()||n.find_first_not_of("0123456789",at+6)!=n.npos)continue;
        if(stem.ends_with(n.substr(at)+"_d"))return true;
    }
    return false;
}
template<class IsNeck>
inline std::vector<int> neckComponents(std::vector<int>& ids,size_t vertices,IsNeck isNeck){
    std::vector<int> parent(vertices,-1);
    auto root=[&](int id){
        while(parent[id]>=0){
            if(parent[parent[id]]>=0)parent[id]=parent[parent[id]];
            id=parent[id];
        }
        return id;
    };
    for(size_t i=0;i<ids.size();i+=3)for(int j=1;j<3;++j){
        auto a=root(ids[i]),b=root(ids[i+j]);
        if(a==b)continue;
        if(parent[a]>parent[b])std::swap(a,b);
        parent[a]+=parent[b];parent[b]=a;
    }
    std::vector<bool> neck(vertices);
    for(int id:ids)if(isNeck(id))neck[root(id)]=true;
    std::vector<int> skin;
    size_t write=0;
    for(int id:ids){
        if(neck[root(id)])skin.push_back(id);
        else ids[write++]=id;
    }
    ids.resize(write);
    return skin;
}
// Optional readback for offline comparison. Keep file order, including
// controls not driven by the game and materials invisible at rest.
struct SourceTables {
    std::vector<std::string> bones,morphs,materials;
    std::vector<int> parents,morphKinds;
    std::vector<bool> dynamicBones;
    std::vector<Grant> grants;
    std::vector<RigWeight> weights; // Original indices, before resolving helpers or twists.
    std::vector<RigPoint> pivots,positions;
    std::vector<std::vector<RigMorph>> authored;
    std::vector<size_t> partMaterial;
    std::vector<std::vector<int>> sourceIndices; // PMX order after any material splits
    std::vector<int> faceIndices; // includes materials hidden at rest
    std::map<std::string,int> channelSource;
    std::array<size_t,5> skinTypes{};
};
// Optional render data, in rig.parts order, including extra skin parts and
// accessories. Keep PMX units and unpremultiplied RGBA until material fitting.
// These streams are deliberately outside the shared ExternalPart ABI.
struct OutlinePart {
    bool enabled{},valid{};
    float width{};
    std::array<float,4> color{};
    std::vector<float> scale; // expanded triangle corners, not PMX vertex IDs
};
using OutlineData=std::vector<OutlinePart>;

inline void readMorphs(Reader& r,ExternalRig& rig,const std::vector<std::vector<int>>& sources,
                       size_t vertices,int vi,int bi,int mi,int moi,int ri,SourceTables* tables=nullptr,
                       ExternalRig* unadapted=nullptr){
    // A group may refer forward to unnamed vertex morphs. Index records
    // first, then expand only channels used by the native face driver.
    struct Morph {std::string key;int kind,count;size_t offset;bool brow;};
    const int widths[]={moi+4,vi+12,bi+28,vi+16,vi+16,vi+16,vi+16,vi+16,mi+113,moi+4,ri+25};
    std::vector<Morph> shapes(r.count(8192));
    for(auto& shape:shapes){
        auto label=r.str();auto english=r.str();int panel=r.byte();
        shape.key=channel(label);
        if(shape.key.empty())shape.key=channel(english);
        // Native brow 013 and 014 are approximately uniform +/-10 mm
        // translations on the 19 reference heads. Avoid prop controls
        // with the same short names and prefer authored numbered shapes.
        if(shape.key.empty()&&panel==1&&(label=="上"||label=="下")){
            shape.key=label=="上"?"brow_013":"brow_014";shape.brow=true;
        }
        shape.kind=r.byte();shape.count=r.count();shape.offset=r.pos;
        if(tables){tables->morphs.push_back(label);tables->morphKinds.push_back(shape.kind);}
        if(shape.kind>10)throw std::runtime_error("PMX Morph 类型异常");
        r.take(size_t(widths[shape.kind])*shape.count);
    }
    auto end=r.pos;
    size_t operations=0,expanded=0;
    std::set<std::string> used;
    std::vector<bool> active(shapes.size());
    for(bool generated:{false,true})for(auto& shape:shapes){
        if(shape.brow!=generated||shape.key.empty()||used.contains(shape.key))continue;
        std::vector<RigPoint> delta(vertices),original;
        if(unadapted||(tables&&!tables->positions.empty()))original.resize(vertices);
        auto add=[&](auto&& self,int id,float scale,int depth)->bool{
            if(id<0||size_t(id)>=shapes.size())throw std::runtime_error("PMX 组合表情索引异常");
            if(active[id]||depth>32)throw std::runtime_error("PMX 组合表情循环或层级过深");
            auto& s=shapes[id];
            if(s.kind!=0&&s.kind!=1)return false; // do not apply partial bone/material groups
            operations+=s.count;
            if(operations>4000000||!std::isfinite(scale))throw std::runtime_error("PMX 组合表情超出限制");
            active[id]=true;
            r.pos=s.offset;
            bool complete=true;
            for(int j=0;j<s.count;++j){
                if(s.kind==1){
                    int index=r.index(vi,true);
                    if(index<0||size_t(index)>=vertices)throw std::runtime_error("PMX 表情顶点索引异常");
                    auto p=r.point(1.f);
                    for(int k=0;k<3;++k){
                        if(!original.empty())original[index][k]+=p[k]*scale;
                        float& value=delta[index][k];value+=(p[k]*.1f)*scale;
                        if(!std::isfinite(value)||std::abs(value)>100)throw std::runtime_error("PMX 表情位移超出范围");
                    }
                }else{
                    int child=r.index(moi);float weight=r.value();
                    auto next=r.pos;
                    if(weight!=0&&!self(self,child,scale*weight,depth+1)){complete=false;break;}
                    r.pos=next;
                }
            }
            active[id]=false;
            return complete;
        };
        if(!add(add,int(&shape-shapes.data()),1.f,0))continue;
        if(generated){
            float peak=.010f;
            for(auto v:delta)peak=std::max(peak,std::abs(v[1]));
            for(auto& v:delta)for(auto& c:v)c*=.010f/peak;
        }
        for(size_t m=0;m<sources.size();++m){
            const auto& ids=sources[m];
            if(!std::any_of(ids.begin(),ids.end(),[&](int i){return delta[i]!=RigPoint{};}))continue;
            expanded+=ids.size();
            if(expanded>24000000)throw std::runtime_error("PMX 表情展开超出限制");
            auto& result=rig.parts[m].morphs.emplace_back();result.name=shape.key;
            if(tables)tables->channelSource.try_emplace(shape.key,int(&shape-shapes.data()));
            result.delta.reserve(ids.size());
            for(int i:ids)result.delta.push_back(delta[i]);
            if(!original.empty()&&(unadapted||!generated)){
                auto& raw=unadapted?unadapted->parts.at(m).morphs.emplace_back():tables->authored.at(m).emplace_back();
                raw.name=shape.key;raw.delta.reserve(ids.size());
                for(int i:ids)raw.delta.push_back(original[i]);
            }
            used.insert(shape.key);
        }
    }
    r.pos=end;
}
// Shared rest surface for preview and stage. Restore the matching normals
// before binding the new palette, as the carrier fitter also rotates them.
struct DisplayRest {
    std::vector<std::vector<RigPoint>> positions,normals;
    float unit=.1f;
    void restore(ExternalRig& rig)const{
        if(positions.empty())return;
        if(rig.profile!="PMX"||positions.size()!=rig.parts.size()||normals.size()!=positions.size())
            throw std::runtime_error("PMX preview layout changed");
        for(size_t i=0;i<positions.size();++i){
            auto& dst=rig.parts[i].vertices;
            const auto& src=positions[i];
            auto& facing=rig.parts[i].normals;
            if(dst.size()!=src.size()||facing.size()!=src.size()||normals[i].size()!=src.size())
                throw std::runtime_error("PMX preview topology changed");
            for(size_t k=0;k<src.size();++k){
                dst[k]={src[k][0]*unit*rig.x,src[k][1]*unit,src[k][2]*unit*rig.z};
                const auto& n=normals[i][k];
                facing[k]={n[0]*rig.x,n[1],n[2]*rig.z};
            }
        }
    }
};
inline ExternalRig readMesh(const fs::path& path,std::string* title,TextureBudget& budget,SourceTables* tables=nullptr,
                            ExternalRig* unadapted=nullptr,DisplayRest* display=nullptr,
                            bool includeHiddenForAudit=false,OutlineData* outlines=nullptr){
    if(display&&unadapted)throw std::runtime_error("Select one PMX reference frame");
    if(includeHiddenForAudit&&(!tables||!unadapted))throw std::runtime_error("PMX source audit required");
    Reader r(path);
    if(std::memcmp(r.take(4),"PMX ",4))throw std::runtime_error("不是 PMX 模型");
    auto version=r.value();
    if((version!=2.f&&version!=2.1f)||r.byte()!=8)throw std::runtime_error("仅支持 PMX 2.0 / 2.1");
    auto encoding=r.byte(),extra=r.byte(),vi=r.byte(),ti=r.byte(),mi=r.byte(),bi=r.byte(),moi=r.byte(),ri=r.byte();
    if(encoding>1||extra>4)throw std::runtime_error("PMX 头部异常");
    for(int size:{vi,ti,mi,bi,moi,ri})if(size!=1&&size!=2&&size!=4)throw std::runtime_error("PMX 索引位宽异常");
    r.utf8=encoding!=0;
    auto model=r.str();if(title&&model.size()<=256)*title=model;
    r.str();r.str();r.str();
    struct Vertex{RigPoint p,n;std::array<float,2> uv;RigWeight w;};
    std::vector<Vertex> vertices(r.count(400000));
    // readMesh appends to the same output when loading .pmxpart files.
    const size_t firstOutline=outlines?outlines->size():0;
    std::vector<float> scales;
    if(outlines)scales.reserve(vertices.size());
    // Optional reference only. Capture PMX-space values before unit conversion,
    // normalization, carrier fitting and synthetic brow-amplitude adjustments.
    std::vector<RigPoint> positions,origins;
    std::vector<RigWeight> weights;
    if(unadapted||display)positions.reserve(vertices.size());
    if(unadapted)weights.reserve(vertices.size());
    for(auto& v:vertices){
        v.p=r.point(.1f,(unadapted||display)?&positions:nullptr);v.n=r.point(1);
        for(float c:v.p)if(std::abs(c)>100)throw std::runtime_error("PMX 顶点超出范围");
        for(float c:v.n)if(std::abs(c)>2)throw std::runtime_error("PMX 法线超出范围");
        v.uv={r.value(),1-r.value()};r.take(extra*16);
        int type=r.byte();if(type>4)throw std::runtime_error("未知 PMX 蒙皮类型");
        if(tables)++tables->skinTypes[type];
        int n=type==0?1:(type==1||type==3)?2:4;
        for(int i=0;i<n;++i)v.w.index[i]=r.index(bi);
        if(n==1)v.w.weight[0]=1;
        else if(n==2){v.w.weight[0]=r.value();v.w.weight[1]=1-v.w.weight[0];if(type==3)r.take(36);}
        else for(auto& w:v.w.weight)w=r.value();
        const float scale=r.value();
        if(outlines)scales.push_back(scale);
    }
    std::vector<int> indices(r.count(900000));
    for(auto& i:indices){i=r.index(vi,true);if(i<0||size_t(i)>=vertices.size())throw std::runtime_error("PMX 顶点索引异常");}
    if(tables)tables->faceIndices=indices;
    std::vector<std::string> files(r.count(4096));
    for(auto& f:files)f=r.str();
    ExternalRig rig;rig.profile="PMX";
    auto root=fs::canonical(path).parent_path();
    std::vector<std::vector<int>> sources;
    size_t offset=0;
    for(int left=r.count(512);left--;){
        auto label=r.str();auto english=r.str();if(label.size()>256||english.size()>256)throw std::runtime_error("PMX 材质名称过长");auto color=r.get<std::array<float,4>>();
        for(float c:color)if(!std::isfinite(c))throw std::runtime_error("PMX 颜色异常");
        auto spec=r.get<std::array<float,3>>();
        if(tables)tables->materials.push_back(label);
        r.take(16); // power and ambient
        const auto flags=r.byte();
        const auto edgeColor=r.get<std::array<float,4>>();
        const auto edgeWidth=r.get<float>();
        int tex=r.index(ti);r.index(ti);r.byte();
        if(r.byte())r.byte();else r.index(ti);
        r.str();auto n=r.count(900000);
        if(n%3||offset+n>indices.size())throw std::runtime_error("PMX 材质分区异常");
        auto start=offset;offset+=n;
        if(!n||(!includeHiddenForAudit&&color[3]<=0))continue;
        if(tables)tables->partMaterial.push_back(tables->materials.size()-1);
        if(rig.parts.size()>=128)throw std::runtime_error("可见材质超过 128 个");
        if(outlines){
            auto& edge=outlines->emplace_back();
            edge.enabled=(flags&0x10)!=0;
            // Previously ignored bytes may contain invalid values even on
            // otherwise usable models. Fall back for this material only.
            auto sane=[](float f){return std::isfinite(f)&&std::abs(f)<=100000.f;};
            edge.valid=sane(edgeWidth)&&std::all_of(edgeColor.begin(),edgeColor.end(),sane);
            if(edge.valid){edge.width=edgeWidth;edge.color=edgeColor;}
        }
        auto& part=rig.parts.emplace_back();part.meshName=part.authoredName=label;part.diffuse=color;
        part.pmxEnglish=english;
        for(float v:spec)if(std::isfinite(v))part.pmxSpecular=std::max(part.pmxSpecular,int(std::clamp(v,0.f,1.f)*48));
        part.pmxSurface=materialSurface(label,color[3]);
        if(part.pmxSurface==Surface::Body&&!english.empty())part.pmxSurface=materialSurface(english,color[3]);
        if(tex!=-1){
            part.texture=texturePath(root,files.at(tex));budget.account(part.texture);
        }
        sources.emplace_back(indices.begin()+start,indices.begin()+offset);
    }
    if(offset!=indices.size()||rig.parts.empty())throw std::runtime_error("PMX 缺少可见网格");
    std::vector<int> parents;
    int bones=r.count(4096);
    std::vector<std::string> original,englishNames;
    for(int i=0;i<bones;++i){
        auto name=r.str();auto en=r.str();
        if(name.size()>256||en.size()>256)throw std::runtime_error("PMX 骨骼名过长");
        original.push_back(name);
        englishNames.push_back(en);
        auto key=role(name.empty()?en:name,i);
        rig.bones.push_back(key);rig.origins.push_back(r.point(.1f,unadapted?&origins:tables?&tables->pivots:nullptr));
        parents.push_back(r.index(bi));r.take(4);int f=r.get<uint16_t>();
        r.take(f&1?bi:12);
        Grant grant;
        if(f&0x300)grant={r.index(bi),r.value(),unsigned(f)};
        if(tables)tables->grants.push_back(grant);
        if(f&0x400)r.take(12);if(f&0x800)r.take(24);if(f&0x2000)r.take(4);
        if(f&32){r.take(bi+8);for(int j=r.count(4096);j--;){r.take(bi);if(r.byte())r.take(24);}}
    }
    resolveAliases(rig.bones,englishNames);
    // Distinguish a three-segment torso from the common two-segment PMX.
    for(int i=0;i<bones;++i)if(original[i]=="上半身1"||original[i]=="上半身１"){
        rig.bones[i]="Spine1";
        for(int j=0;j<bones;++j)if(parents[j]==i&&(original[j]=="上半身2"||original[j]=="上半身２"))
            rig.bones[j]="Spine2";
    }
    // Other exporters number the same chain as upper body, 2, 3.
    for(int i=0;i<bones;++i)if(original[i]=="上半身3"||original[i]=="上半身３"){
        int parent=parents[i];
        if(parent>=0&&parent<bones&&rig.bones[parent]=="Spine1"&&
           (original[parent]=="上半身2"||original[parent]=="上半身２"))rig.bones[i]="Spine2";
    }
    for(int i:parents)rig.parents.push_back(i==-1?"":rig.bones.at(i));
    if(display&&tables)tables->positions=positions;
    for(auto& v:vertices){
        float total=0;
        for(int j=0;j<4;++j){
            auto& w=v.w.weight[j];auto& k=v.w.index[j];
            if(w<0||w>1.001f|| (w>0&&(k<0||k>=bones)))throw std::runtime_error("PMX 蒙皮权重异常");
            if(!w)k=0;total+=w;
        }
        if(total<.001f)throw std::runtime_error("PMX 存在无权重顶点");
        if(unadapted)weights.push_back(v.w);
        else if(tables)tables->weights.push_back(v.w);
        if(display&&std::abs(total-1.f)<.001f){
            // MMD evaluates the weighted sum even for identity transforms.
            // Keep each float multiplication in author units and source order.
            auto& point=positions.at(size_t(&v-vertices.data()));
            for(float& x:point){
                float sum=0;
                for(float w:v.w.weight)if(w>0)sum+=x*w;
                x=sum;
            }
        }
        for(auto& w:v.w.weight)w/=total;
    }
    if(path.extension()!=L".pmxpart")for(size_t m=0;m<sources.size();++m){
        if(!numberedBody(rig.parts[m])||rig.parts.size()>=128)continue;
        auto skin=neckComponents(sources[m],vertices.size(),[&](int id){
            const auto& w=vertices[id].w;
            for(int k=0;k<4;++k)if(w.weight[k]>=.5f&&rig.bones[w.index[k]]=="Neck")return true;
            return false;
        });
        if(skin.empty())continue;
        if(sources[m].empty()){
            rig.parts[m].pmxSurface=Surface::Skin;
            sources[m]=std::move(skin);
        }else{
            rig.parts.push_back(rig.parts[m]);
            if(tables)tables->partMaterial.push_back(tables->partMaterial[m]);
            if(outlines)outlines->push_back(outlines->at(firstOutline+m));
            rig.parts.back().pmxSurface=Surface::Skin;
            sources.push_back(std::move(skin));
        }
    }
    for(size_t m=0;m<sources.size();++m){
        auto& p=rig.parts[m];
        auto* scale=outlines?&outlines->at(firstOutline+m).scale:nullptr;
        if(scale)scale->reserve(sources[m].size());
        for(int index:sources[m]){
            auto& v=vertices[index];p.triangles.push_back(int(p.vertices.size()));
            p.vertices.push_back(v.p);p.normals.push_back(v.n);p.uv.push_back(v.uv);p.skin.push_back(v.w);
            if(scale)scale->push_back(scales[index]);
        }
    }
    if(display)for(auto& indices:sources){
        auto& out=display->positions.emplace_back();
        auto& directions=display->normals.emplace_back();
        out.reserve(indices.size());
        directions.reserve(indices.size());
        for(int id:indices){
            out.push_back(positions.at(id));
            directions.push_back(vertices.at(id).n);
        }
    }
    if(unadapted){
        *unadapted=rig;
        unadapted->origins=std::move(origins);
        for(size_t m=0;m<sources.size();++m){
            auto& part=unadapted->parts[m];
            for(size_t i=0;i<sources[m].size();++i){
                int id=sources[m][i];
                part.vertices[i]=positions[id];part.skin[i]=weights[id];
            }
        }
    }
    if(path.extension()!=L".pmxpart"){
        adapt(rig,parents);blendTwists(rig,original);
        // Resolve ownership by source indices, before carrier support is added.
        // A duplicate label, disconnected chain or parent cycle cannot confer ownership.
        std::vector<int> owner(bones,-1),pathIds;
        for(int i=0;i<bones;++i){
            int j=i;
            while(j>=0&&j<bones&&owner[j]<0){
                owner[j]=0;pathIds.push_back(j);
                if(rig.bones[j]=="Head"){owner[j]=1;break;}
                j=parents[j];
            }
            for(int k:pathIds)owner[k]=j>=0&&j<bones?owner[j]:0;
            pathIds.clear();
        }
        auto head=std::find(rig.bones.begin(),rig.bones.end(),"Head");
        if(head!=rig.bones.end())for(auto& p:rig.parts)if(p.pmxSurface==Surface::Hair){
            auto center=rig.origins.at(head-rig.bones.begin());
            p.pmxHead.reserve(p.skin.size());
            for(auto& w:p.skin){
                float mass=0;
                for(int k=0;k<4;++k)if(w.weight[k]>0&&owner.at(w.index[k]))mass+=w.weight[k];
                auto x=p.vertices.at(p.pmxHead.size());
                p.pmxHead.push_back({std::clamp(mass,0.f,1.f),x[0]-center[0],x[2]-center[2]});
            }
        }
    }
    if(tables&&!tables->positions.empty())tables->authored.resize(sources.size());
    readMorphs(r,rig,sources,vertices.size(),vi,bi,mi,moi,ri,tables,unadapted);
    // Some mesh-only PMX writers omit the simulation tail. Consume a
    // complete rigid-body table or leave the old anatomical binding intact.
    if(tables&&display&&r.pos<r.buf.size()){
        try{
            auto skipName=[&]{r.take(r.count(1024*1024));};
            for(int f=r.count(65536);f--;){
                skipName();skipName();r.take(1);
                for(int j=r.count();j--;){
                    int kind=r.byte();
                    if(kind>1)throw std::runtime_error("PMX display entry");
                    r.take(kind?moi:bi);
                }
            }
            std::vector<bool> dynamic(bones);
            for(int j=r.count(65536);j--;){
                skipName();skipName();
                int b=r.index(bi);
                r.take(1+2+1+3*12+5*4);
                int mode=r.byte();
                if(b< -1||b>=bones||mode>2)throw std::runtime_error("PMX rigid body");
                if(mode&&b>=0)dynamic[b]=true;
            }
            tables->dynamicBones=std::move(dynamic);
        }catch(const std::runtime_error&){tables->dynamicBones.clear();}
    }
    if(tables&&unadapted)tables->pivots=unadapted->origins;
    if(tables){tables->bones=std::move(original);tables->parents=std::move(parents);tables->sourceIndices=std::move(sources);}
    return rig;
}

// Meter-based exports are ten times smaller after the default PMX conversion.
// Require independent vertical and lateral evidence before changing units.
// Return metres per authored unit, without estimating a scale from a joint ratio.
inline float normalizeUnits(ExternalRig& rig){
    auto joint=[&](const char* key)->const RigPoint*{
        auto it=std::find(rig.bones.begin(),rig.bones.end(),key);
        return it==rig.bones.end()?nullptr:&rig.origins.at(it-rig.bones.begin());
    };
    auto head=joint("Head"),foot=joint("LeftFoot"),left=joint("LeftHand"),right=joint("RightHand");
    if(!head||!foot||!left||!right)return .1f;
    float height=(*head)[1]-(*foot)[1],span=std::abs((*left)[0]-(*right)[0]);
    if(height<.08f||height>.21f||span<.06f||span>.22f)return .1f;
    auto scale=[](auto& points){for(auto& p:points)for(float& c:p)c*=10.f;};
    scale(rig.origins);
    for(auto& part:rig.parts){
        scale(part.vertices);
        for(auto& h:part.pmxHead){h.x*=10;h.z*=10;}
        for(auto& morph:part.morphs)scale(morph.delta);
    }
    return 1.f;
}

// Sidecars use the body model's rest coordinates. Keep them out of the
// human rig solver: their own skeletons need not contain any human joints.
inline ExternalRig read(const fs::path& path,std::string* title=nullptr,SourceTables* tables=nullptr,
                        DisplayRest* display=nullptr,OutlineData* outlines=nullptr){
    TextureBudget budget;
    if(display)*display={};
    if(tables)*tables={};
    if(outlines)outlines->clear();
    auto rig=readMesh(path,title,budget,tables,nullptr,display,false,outlines);
    using Slot=ExternalPart::Attachment;
    size_t corners=0;
    for(auto& p:rig.parts)corners+=p.vertices.size();
    for(auto slot:{Slot::Wings,Slot::Stand}){
        auto file=path;
        file.replace_extension(slot==Slot::Wings?L".wings.pmxpart":L".stand.pmxpart");
        if(!fs::exists(file))continue;
        if(!fs::is_regular_file(file)||fs::canonical(file).parent_path()!=fs::canonical(path).parent_path())
            throw std::runtime_error("附件必须位于人物目录");
        auto addon=readMesh(file,nullptr,budget,nullptr,nullptr,display,false,outlines);
        auto joint=std::find(rig.bones.begin(),rig.bones.end(),slot==Slot::Wings?"Spine1":"Hips");
        if(joint==rig.bones.end()&&slot==Slot::Wings)joint=std::find(rig.bones.begin(),rig.bones.end(),"Spine");
        if(joint==rig.bones.end())throw std::runtime_error("人物缺少附件挂点");
        for(auto& part:addon.parts){
            corners+=part.vertices.size();
            if(corners>900000||rig.parts.size()>=128)throw std::runtime_error("附件超出模型容量");
            part.attachment=slot;
            part.morphs.clear();
            RigWeight rigid{};
            rigid.index[0]=int(joint-rig.bones.begin());rigid.weight[0]=1;
            part.skin.assign(part.vertices.size(),rigid);
            rig.parts.push_back(std::move(part));
        }
    }
    float unit=normalizeUnits(rig);
    if(display)display->unit=unit;
    return rig;
}
}
