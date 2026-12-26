// Offline matched-pose test. MMD uses row vectors. A Unity bind serialized
// in column-major order can be read directly as its row-vector transpose.
#include "ExternalPmx.hpp"
#include "PmxBdef.hpp"
#include "ExternalStrands.hpp"
#include "ExternalPanelFit.hpp"
#include "NativeSkirtSkin.hpp"
#include "PmxSkin.hpp"
#include <nlohmann/json.hpp>
#include <windows.h>
#include <directxmath.h>
#include "../tools/ExternalModel/Preview.hpp"
#include <iostream>
#include <numeric>
using namespace GakuActors;
using namespace DirectX;
namespace fs=std::filesystem;
using J=nlohmann::json;
using M=XMMATRIX;
using V=XMVECTOR;

static M matrix(const RigMatrix& v){
    XMFLOAT4X4 f(v.data());
    return XMLoadFloat4x4(&f);
}
static RigMatrix values(const M& m){
    XMFLOAT4X4 f;XMStoreFloat4x4(&f,m);
    RigMatrix a;std::memcpy(a.data(),&f,sizeof(f));return a;
}
struct Frame{
    std::vector<M> bones;
    std::vector<float> weights;
    std::vector<std::array<float,17>> materials;
    Frame(fs::path file,int n,const pmx_model::SourceTables& t){
        std::ifstream in(file);
        float time;size_t b,w,s;
        if(!(in>>time>>b>>w>>s)||std::abs(time*30-n)>.001f||b!=t.bones.size()||
            w!=t.morphs.size()||s!=t.materials.size())throw std::runtime_error("frame header");
        auto read=[&](auto& a){for(float& x:a)if(!(in>>x)||!std::isfinite(x))throw std::runtime_error("bad sample");};
        for(size_t i=0;i<b;++i){RigMatrix a;read(a);bones.push_back(matrix(a));}
        weights.resize(w);read(weights);materials.resize(s);for(auto& a:materials)read(a);
    }
};
static V vec(const RigPoint& p){return XMVectorSet(p[0],p[1],p[2],0);}
static RigPoint point(V v){return {XMVectorGetX(v),XMVectorGetY(v),XMVectorGetZ(v)};}
static V deform(const RigWeight& w,const std::vector<M>& transforms,V v){
    V out=XMVectorZero();
    for(int i=0;i<4;++i)if(w.weight[i]>0)
        out=XMVectorAdd(out,XMVectorScale(XMVector3TransformCoord(v,transforms.at(w.index[i])),w.weight[i]));
    return out;
}
static J stats(std::vector<float>& errors){
    if(errors.empty())return nullptr;
    double sq=0;for(float x:errors){if(!std::isfinite(x))throw std::runtime_error("nonfinite");sq+=double(x)*x;}
    std::sort(errors.begin(),errors.end());
    return {{"corners",errors.size()},{"rms",std::sqrt(sq/errors.size())},{"p95",errors[(errors.size()-1)*95/100]},{"max",errors.back()}};
}
// Carrier parent groups affected by this three-joint fixture. Non-driven
// secondary bones remain rigid under the nearest supported carrier group.
static std::string driver(const std::string& name){
    if(name=="Head"||name.find("Hair")!=name.npos||name.find("Ear")!=name.npos)return "Head";
    for(auto side:{std::string("Left"),std::string("Right")}){
        if(name.starts_with(side+"Hand")||name.starts_with(side+"ForeArm")||
           (side=="Left"&&name.starts_with("LeftArm")))return side=="Left"?"LeftArm":"RightForeArm";
    }
    return "";
}
int wmain(int argc,wchar_t** argv)try{
    const bool grid=argc>1&&std::wstring_view(argv[argc-1])==L"--full-grid";
    if(grid)--argc;
    if(argc!=4&&argc!=5)return 2;
    fs::path dir=argv[3];
    TargetRig target;
    auto data=J::parse(std::ifstream(fs::path(argv[1])));
    for(auto& [k,v]:data.items())target[k].bind=v.get<RigMatrix>();
    pmx_model::SourceTables tab;pmx_model::TextureBudget budget;
    ExternalRig raw;
    auto rig=pmx_model::readMesh(argv[2],nullptr,budget,&tab,&raw);
    if(tab.skinTypes[3]||tab.skinTypes[4])throw std::runtime_error("requires BDEF");
    pmx_model::SourceTables allTab;
    ExternalRig fullSource;
    if(grid){
        // Include alpha-zero controls in the source-only comparison. They have
        // no live renderer, so they cannot be silently counted as fitted.
        pmx_model::TextureBudget auditBudget;
        pmx_model::readMesh(argv[2],nullptr,auditBudget,&allTab,&fullSource,nullptr,true);
        if(allTab.faceIndices!=tab.faceIndices||allTab.bones!=tab.bones)
            throw std::runtime_error("source audit mismatch");
    }
    const float unit=pmx_model::normalizeUnits(rig);
    auto stream=[&](std::string file){
        std::ofstream out;
        out.exceptions(std::ios::badbit|std::ios::failbit);
        out.open(dir/file,std::ios::binary);
        return out;
    };
    if(grid){
        static_assert(sizeof(int)==4&&sizeof(RigPoint)==12);
        auto pmx=stream("pmx-triangles.i32");
        pmx.write(reinterpret_cast<const char*>(tab.faceIndices.data()),tab.faceIndices.size()*sizeof(int));
        auto layout=stream("source-indices.i32");
        for(auto& ids:tab.sourceIndices)
            layout.write(reinterpret_cast<const char*>(ids.data()),ids.size()*sizeof(int));
        auto full=stream("all-indices.i32");
        for(auto& ids:allTab.sourceIndices)
            full.write(reinterpret_cast<const char*>(ids.data()),ids.size()*sizeof(int));
        pmx.close();layout.close();full.close();
    }
    // Optional parts affect the fitted body (notably rear-lock clearance).
    // Load the production assembly for fitting, while the native reference
    // and output samples remain restricted to the original PMX corners.
    bool wings=fs::is_regular_file(fs::path(argv[2]).replace_extension(L".wings.pmxpart"));
    bool stand=fs::is_regular_file(fs::path(argv[2]).replace_extension(L".stand.pmxpart"));
    pmx_model::DisplayRest display;
    pmx_model::SourceTables sourceTables;
    rig=pmx_model::read(argv[2],nullptr,&sourceTables,&display);
    if(grid){
        pmx_model::DisplayRest authored;
        auto card=pmx_model::read(argv[2],nullptr,nullptr,&authored);
        pmx_model::fit(card,target);
        authored.restore(card);
        auto preview=stream("preview.f32");
        for(size_t k=0;k<raw.parts.size();++k){
            auto& points=card.parts.at(k).vertices;
            if(points.size()!=raw.parts[k].vertices.size())throw std::runtime_error("preview topology");
            auto normals=card.parts.at(k).normals;
            for(auto& n:normals){n[0]*=card.x;n[2]*=card.z;}
            if(normals!=raw.parts[k].normals)throw std::runtime_error("preview normals");
            for(auto v:points){
                v[0]*=card.x;v[2]*=card.z;
                preview.write(reinterpret_cast<const char*>(v.data()),sizeof v);
            }
        }
        preview.close();
    }
    auto names=rig.bones;
    // Optional native skin from the current carrier. Never infer the
    // skeleton from the default preview rig when an audit is available.
    NativeSkirtSkin skirt;
    if(argc==5){
        fs::path file=argv[4];int count{};
        if(!std::ifstream(file,std::ios::binary).read(reinterpret_cast<char*>(&count),sizeof(count))||
           count<1||!skirt.read(file,count,target))throw std::runtime_error("carrier skin mismatch");
    }
    pmx_model::Stage stage;
    auto plan=stage.bind(rig,target,argc==5?&skirt:nullptr,sourceTables,display);
    if(rig.parts.size()<raw.parts.size())throw std::runtime_error("partition mismatch");
    for(size_t i=0;i<rig.parts.size();++i)
        if((rig.parts[i].attachment==ExternalPart::Attachment::None)!=(i<raw.parts.size()))
            throw std::runtime_error("unexpected attachment order");
    pmx_model::Skin skin;
    if(!skin.prepare(sourceTables,rig,plan,stage,display.unit))throw std::runtime_error("Expected BDEF palette");
    std::vector<pmx_model::Skin::Part> streams;
    for(size_t i=0;i<raw.parts.size();++i)streams.push_back(skin.partition(i,rig.parts.at(i),{}));
    auto keys=J::parse(std::ifstream(dir/"keys.json"));
    Frame base(dir/"0.txt",0,tab);
    M axis=XMMatrixScaling(float(rig.x),1,float(rig.z));
    ExternalStrands strands;
    strands.prepare(rig,plan);
    ExternalCloth cloth;
    ExternalPanelFit panel;
    if(plan.nativeSkirt.empty())cloth.prepare(rig,plan);
    else panel.prepare(rig,plan);
    PreviewTextures textures;
    for(auto& p:rig.parts)if(!p.texture.empty()&&!textures.count(p.texture)){
        size_t max=192u<<20;
        if(!ReadExternalTexture(p.texture,textures[p.texture],max))throw std::runtime_error("texture");
    }
    J result={{"unit",unit},{"skinTypes",tab.skinTypes},{"roles",names},{"targets",plan.targets}};
    result["nativeSkirt"]=plan.nativeSkirt;
    result["hasStand"]=stand;
    result["hasWings"]=wings;
    if(keys.size()!=9)throw std::runtime_error("incomplete fixture");
    // Compare displacement against each path's evaluated first frame.
    // Retain absolute positions to expose static differences independently.
    result["reference"]="MMDExport bone matrices and morphs + CPU BDEF in PMX units";
    result["axis"]={rig.x,1,rig.z};
    struct Baseline { RigPoint native,carrier,calibrated; };
    std::vector<std::vector<Baseline>> first(raw.parts.size());
    std::vector<float> restError;
    int n=0;
    for(auto& key:keys){
        if(key.at("frame")!=n)throw std::runtime_error("frame order");
        std::ofstream mesh,bdef;
        if(grid){
            mesh=stream(std::to_string(n)+".fitted.f32");
            bdef=stream(std::to_string(n)+".bdef.f32");
        }
        Frame current(dir/(std::to_string(n)+".txt"),n,tab);
        J row={{"frame",n}};
        std::vector<RigMatrix> worldPose;
        for(auto& m:current.bones)worldPose.push_back(values(m));
        pmx_model::BdefPose bdefPose(raw.origins,tab.parents,worldPose);
        row["sourcePose"]={{"inherited",bdefPose.inherited},{"rotations",bdefPose.rotations},
                           {"translations",bdefPose.translations}};
        std::vector<M> native;
        for(auto& m:bdefPose.skin)native.push_back(matrix(m));
        std::map<std::string,M> pose,referencePose;
        for(auto& [index,q]:key.at("bones").items()){
            auto id=std::stoul(index);auto name=names.at(id);
            auto rotation=XMMatrixRotationQuaternion(XMVectorSet(q[0],q[1],q[2],q[3]));
            auto bind=matrix(target.at(name).bind);
            auto world=XMMatrixInverse(nullptr,bind);
            auto pivot=world.r[3];
            auto delta=XMMatrixTranslationFromVector(XMVectorNegate(pivot))*axis*rotation*axis*XMMatrixTranslationFromVector(pivot);
            pose[name]=delta;
            auto sourcePivot=base.bones[id].r[3];
            referencePose[name]=XMMatrixTranslationFromVector(XMVectorNegate(sourcePivot))*rotation*
                XMMatrixTranslationFromVector(sourcePivot);
            auto rel=axis*delta*axis;
            auto diff=native[id]*XMMatrixTranspose(rel);
            // Compare the 3x3 blocks only. Translation is in different units.
            auto actual=values(native[id]),expected=values(rel);
            float maxRotationError=0;
            for(int y=0;y<3;++y)for(int x=0;x<3;++x)
                maxRotationError=std::max(maxRotationError,std::abs(actual[4*y+x]-expected[4*y+x]));
            float trace=XMVectorGetX(diff.r[0])+XMVectorGetY(diff.r[1])+XMVectorGetZ(diff.r[2]);
            row["driven"][name]={{"mmdWorld",values(current.bones[id])},{"actorsWorld",values(world*delta)},
                {"rotationMaxAbs",maxRotationError},
                {"degrees",XMConvertToDegrees(std::acos(std::clamp((trace-1)*.5f,-1.f,1.f)))}};
        }
        std::vector<RigMatrix> inputs;
        for(size_t k=0;k<stage.native.size();++k){
            auto group=driver(plan.targets[k]);
            inputs.push_back(values(pose.count(group)?pose.at(group):XMMatrixIdentity()));
        }
        auto output=stage.evaluate(inputs);
        auto motion=skin.motion(stage,output);
        std::vector<M> carrier,sameRest,calibrated;
        for(size_t k=0;k<plan.targets.size();++k){
            auto& name=plan.targets[k];
            auto group=driver(name);
            carrier.push_back(k<inputs.size()?matrix(inputs[k]):XMMatrixIdentity());
            calibrated.push_back(matrix(output[k]));
            sameRest.push_back(referencePose.count(group)?referencePose.at(group):XMMatrixIdentity());
            if(!pmx_model::humanoid(name)||std::count(names.begin(),names.end(),name)!=1)continue;
            auto id=std::find(names.begin(),names.end(),name)-names.begin();
            auto rest=XMMatrixInverse(nullptr,matrix(target.at(name).bind));
            auto local=values(axis*carrier.back()*axis),observed=values(native.at(id));
            float error=0;
            for(int y=0;y<3;++y)for(int x=0;x<3;++x)
                error=std::max(error,std::abs(local[4*y+x]-observed[4*y+x]));
            auto displacement=XMVectorSubtract(current.bones[id].r[3],base.bones[id].r[3]);
            auto actorWorld=rest*carrier.back();
            auto diff=XMVectorSubtract(actorWorld.r[3]-rest.r[3],XMVectorScale(XMVector3TransformNormal(displacement,axis),unit));
            auto adjustedRest=XMMatrixTranslationFromVector(vec(stage.pivots[k]));
            auto adjustedWorld=adjustedRest*calibrated.back();
            auto adjustedDiff=adjustedWorld.r[3]-adjustedRest.r[3]-XMVectorScale(XMVector3TransformNormal(displacement,axis),unit);
            row["shared"][name]={{"index",id},{"rotationMaxAbs",error},
                {"calibratedOriginMotionMm",1000*XMVectorGetX(XMVector3Length(adjustedDiff))},
                {"calibratedWorld",values(adjustedWorld)},
                {"originMotionMm",1000*XMVectorGetX(XMVector3Length(diff))},{"actorsWorld",values(actorWorld)}};
        }
        std::map<std::string,float> active;
        for(auto& [index,value]:key.at("morphs").items()){
            int id=std::stoi(index);
            if(tab.morphKinds.at(id)!=1)throw std::runtime_error("fixture requires direct vertex morphs");
            if(std::abs(value.get<float>()-current.weights.at(id))>.0001f)throw std::runtime_error("morph weight");
            auto ch=pmx_model::channel(tab.morphs.at(id));
            if(tab.channelSource.at(ch)!=id)throw std::runtime_error("morph resolution");
            active[ch]=value.get<float>();row["morphs"][ch]=current.weights[id];
        }
        if(grid){
            auto all=stream(std::to_string(n)+".all-bdef.f32");
            for(auto& part:fullSource.parts){
                for(size_t i=0;i<part.vertices.size();++i){
                    auto v=vec(part.vertices[i]);
                    for(auto& shape:part.morphs)if(active.count(shape.name))
                        v=XMVectorAdd(v,XMVectorScale(vec(shape.delta[i]),current.weights.at(allTab.channelSource.at(shape.name))));
                    auto position=bdefPose.deform(point(v),part.skin.at(i));
                    all.write(reinterpret_cast<const char*>(position.data()),sizeof position);
                }
            }
            all.close();
        }
        std::map<RigMatrix,std::vector<size_t>> groups;
        for(size_t i=0;i<calibrated.size();++i)groups[values(calibrated[i])].push_back(i);
        for(auto& [matrix,ids]:groups)row["pose"]["groups"].push_back(J::array({matrix,ids}));
        row["pose"]["morphs"]=active;
        auto rendered=rig;
        auto replay=[&](auto& solver){
            if(solver.used.empty())return;
            for(int k:solver.used)solver.skin.at(k)=values(calibrated.at(k));
            solver.solve();
            for(size_t j=0;j<solver.parts.size();++j){
                if(!strands.used.empty()&&!strands.parts[j].links.empty())continue;
                for(auto [i,k]:solver.parts[j].links)
                    rendered.parts[j].vertices.at(i)=ExternalCloth::add(solver.cloth.at(k).rest,solver.offset.at(k));
            }
        };
        replay(cloth);replay(panel);
        if(!strands.skin.empty()){
            for(auto k:strands.used)strands.skin[k]=values(calibrated.at(k));
            auto mass=strands.yawMass;
            strands.yawMass.clear();strands.solve();
            auto check=[&](){return std::array<size_t,3>{strands.torso.crossings(strands,strands.scale),
                strands.sleeves.crossings(strands,strands.scale),strands.rollShell.crossings(strands,strands.scale)};};
            auto before=check();
            auto previous=strands.offset;
            strands.yawMass=std::move(mass);strands.solve();
            auto after=check();
            for(int k=0;k<3;++k)if(after[k]>before[k])throw std::runtime_error("contact regression");
            row["contacts"]={{"before",before},{"after",after},{"eligible",strands.yawMass.size()},
                             {"changed",previous!=strands.offset}};
            for(size_t j=0;j<strands.parts.size();++j)
                for(auto [i,k]:strands.parts[j].links)
                    rendered.parts[j].vertices[i]=ExternalCloth::add(strands.cloth[k].rest,strands.offset[k]);
        }
        std::vector<float> adjusted;
        float peak=-1;
        std::vector<float> errors,controlled;
        std::vector<RigPoint> requested(strands.cloth.size());
        std::vector<bool> assigned(requested.size());
        size_t changed=0,skinDiff=0;
        float split=0;
        for(size_t j=0;j<raw.parts.size();++j){
            auto& a=rig.parts[j];auto& b=raw.parts[j];auto& out=rendered.parts[j];
            std::vector<RigPoint> before(a.vertices.size()),solved(before.size()),offsets(before.size());
            auto apply=[&](auto& solver){
                if(solver.used.empty()||solver.parts[j].links.empty())return false;
                for(auto [id,k]:solver.parts[j].links)offsets.at(id)=solver.offset.at(k);
                return true;
            };
            if(!apply(strands)&&!apply(cloth))apply(panel);
            skin.draw(streams[j],motion,output,stage.hips,active,{},before.data());
            skin.draw(streams[j],motion,output,stage.hips,active,offsets,solved.data());
            for(size_t i=0;i<before.size();++i){
                if(before[i]!=solved[i])++changed;
            }
            if(a.vertices.size()!=b.vertices.size())throw std::runtime_error("corner order");
            // The game independently decodes the source part and constructs
            // the same dense palette, in ascending PMX bone index order.
            std::set<int> used;
            for(auto& w:b.skin)for(int k=0;k<4;++k)if(w.weight[k]>0)used.insert(w.index[k]);
            std::map<RigMatrix,std::vector<size_t>> sourceGroups;
            size_t ordinal=0;
            for(int id:used)sourceGroups[values(native.at(id))].push_back(ordinal++);
            J palette=J::array();
            for(auto& [m,ids]:sourceGroups)palette.push_back(J::array({m,ids}));
            std::vector<float> local,matching,corrected;
            J samples=J::array();
            std::map<std::string,double> influence;
            size_t outliers=0;
            std::vector<RigPoint> exact;
            if(!strands.skin.empty()&&!strands.parts[j].links.empty())exact.resize(a.vertices.size());
            auto mat=tab.partMaterial.at(j);
            auto& color=current.materials.at(mat);
            float change=0;
            for(int k=0;k<4;++k)change=std::max(change,std::abs(color[k]-a.diffuse[k]));
            std::vector<std::pair<const RigMorph*,float>> src,dst;
            for(auto& shape:b.morphs)if(active.count(shape.name))src.emplace_back(&shape,current.weights.at(tab.channelSource.at(shape.name)));
            for(auto& shape:a.morphs)if(active.count(shape.name))dst.emplace_back(&shape,active.at(shape.name));
            for(size_t i=0;i<a.vertices.size();++i){
                auto v=vec(a.vertices[i]),u=vec(b.vertices[i]);
                auto va=v,ub=u;
                for(auto [shape,w]:src)ub=XMVectorAdd(ub,XMVectorScale(vec(shape->delta[i]),w));
                for(auto [shape,w]:dst)va=XMVectorAdd(va,XMVectorScale(vec(shape->delta[i]),w));
                auto x=deform(a.skin[i],carrier,va);
                auto y=vec(bdefPose.deform(point(ub),b.skin[i]));
                // Counterfactual: retain fitted influences but remove changes
                // in proportions, bind centers and A/T stance from this metric.
                auto probe=deform(a.skin[i],sameRest,ub);
                auto residual=unit*1000*XMVectorGetX(XMVector3Length(XMVectorSubtract(probe,y)));
                matching.push_back(residual);controlled.push_back(residual);
                if(residual>10.f){
                    ++outliers;
                    for(int k=0;k<4;++k)if(a.skin[i].weight[k]>0)
                        influence[plan.targets.at(a.skin[i].index[k])]+=a.skin[i].weight[k];
                }
                auto finalPoint=vec(solved[i]);
                if(before[i]!=skin.toGame(point(y)))++skinDiff;
                if(grid){
                    auto aPoint=point(finalPoint),sPoint=point(y);
                    mesh.write(reinterpret_cast<const char*>(aPoint.data()),sizeof aPoint);
                    bdef.write(reinterpret_cast<const char*>(sPoint.data()),sizeof sPoint);
                }
                if(!n){
                    first[j].push_back({point(y),point(x),point(finalPoint)});
                    restError.push_back(unit*1000*XMVectorGetX(XMVector3Length(y-u)));
                }
                const auto& baseline=first[j].at(i);
                auto start=vec(baseline.calibrated);
                out.vertices[i]=point(finalPoint);
                auto mm=XMVectorScale(XMVector3TransformNormal(y-vec(baseline.native),axis),unit);
                if(!exact.empty())exact[i]=point(start+mm);
                auto distance=1000*XMVectorGetX(XMVector3Length(finalPoint-start-mm));
                corrected.push_back(distance);adjusted.push_back(distance);
                // Hold out the full-surface maximum for a separate Unity
                // readback. It must not bias the uniform sample statistics.
                if(distance>peak){
                    peak=distance;
                    row["peak"]={{"part",j},{"i",i},{"distanceMm",distance},{"mmdDelta",point(mm)},
                        {"actors",point(finalPoint)},{"actorsRest",point(start)},
                        {"pmxDeformed",point(y)},{"pmxRest",baseline.native}};
                }
                if(i%std::max(size_t(1),(a.vertices.size()+47)/48)==0)
                    samples.push_back({{"i",i},{"mmdDelta",point(mm)},{"carrierRest",point(v)},{"actors",point(finalPoint)},
                                       {"skinOnly",before[i]},
                                       {"pmxSource",point(u)},{"pmxDeformed",point(y)}});
                auto e=1000*XMVectorGetX(XMVector3Length(x-vec(baseline.carrier)-mm));
                local.push_back(e);errors.push_back(e);
            }
            if(!exact.empty())for(auto [i,k]:strands.parts[j].links){
                if(assigned[k]){
                    auto d=vec(requested[k])-vec(exact[i]);
                    split=std::max(split,1000*XMVectorGetX(XMVector3Length(d)));
                }else {requested[k]=exact[i];assigned[k]=true;}
            }
            row["parts"].push_back({{"index",mat},{"name",a.authoredName},{"material",pmx_model::nativeMaterial(a.pmxSurface)},
                {"sourceGroups",palette},{"diffuse",a.diffuse},{"diffuseMaxDelta",change},{"motionMm",stats(local)},
                {"sameRestMm",stats(matching)},{"over10mm",outliers},{"weightMassOver10mm",influence},
                {"correctedMm",stats(corrected)},{"samples",samples}});
        }
        if(!strands.skin.empty()){
            // Independent feasibility diagnostic. Apply the MMD displacement
            // to fitted rest locks only, never to the evaluated actor.
            if(std::find(assigned.begin(),assigned.end(),false)!=assigned.end())
                throw std::runtime_error("missing strand point");
            for(auto surface:{&strands.torso,&strands.sleeves,&strands.rollShell}){
                auto s=*surface;
                size_t hits=0;
                if(!s.tree.empty()){
                    for(size_t i=0;i<s.samples.size();++i){
                        auto& a=s.samples[i];s.points[i]=ExternalCloth::point(strands.matrix(a.w),a.rest);
                    }
                    for(size_t i=s.tree.size();i-->0;)s.refit(i);
                    s.moved=requested;
                    for(auto& t:s.locks)hits+=s.hit(0,t,s.bounds(s.moved,t),14,strands.scale);
                }
                row["contacts"]["sourceTravelHits"].push_back(hits);
            }
            row["contacts"]["sourceNodeSplitMm"]=split;
        }
        row["motionMm"]=stats(errors);
        row["correctedMm"]=stats(adjusted);
        row["skinNonzero"]=skinDiff;
        row["contactChanged"]=changed;
        row["sameRestMm"]=stats(controlled);
        rendered.parts.resize(raw.parts.size());
        if(!RenderExternalCard(rendered,textures,dir/("actors"+std::to_string(n)+".png"),false,0))
            throw std::runtime_error("preview failed");
        if(grid){mesh.close();bdef.close();}
        result["frames"].push_back(row);std::cout<<n<<" "<<row["motionMm"]["rms"]<<std::endl;
        ++n;
    }
    result["sourceRestMm"]=stats(restError);
    std::ofstream(dir/"comparison.json")<<result.dump(1);
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
