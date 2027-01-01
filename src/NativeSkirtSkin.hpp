#pragma once
#include "ExternalFbx.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace GakuActors {
// Only the skin influences of the installed costume are cached. The actual
// transform references, bind poses and animation jobs belong to this actor.
struct NativeSkirtSkin {
    struct SourceCorner { RigPoint point; RigWeight skin; };
    // Material splits can differ by a float rounding step. Thigh clearance
    // can round those points together after native weight smoothing. Only
    // share a driver when source influences agree and final positions match.
    static void keepSeams(ExternalRig& rig,const std::vector<std::pair<size_t,size_t>>& panels,
                          const std::vector<SourceCorner>& source){
        if(source.empty())return;
        std::map<RigPoint,size_t> first;
        for(size_t k=0;k<panels.size();++k){
            auto [i,j]=panels[k];
            auto [it,added]=first.emplace(rig.parts[i].vertices[j],k);
            if(added)continue;
            auto [a,b]=panels[it->second];
            if(a==i)continue;
            auto& x=source[it->second];auto& y=source[k];
            bool same=true;
            for(int d=0;d<3;++d)if(std::abs(x.point[d]-y.point[d])>1.e-7f)same=false;
            for(int d=0;d<4&&same;++d){
                if(x.skin.weight[d]!=y.skin.weight[d])same=false;
                else if(x.skin.weight[d]>0&&rig.bones[x.skin.index[d]]!=rig.bones[y.skin.index[d]])same=false;
            }
            if(same)rig.parts[i].skin[j]=rig.parts[a].skin[b];
        }
    }
    struct Sample {RigPoint p;float weights[4];uint16_t ids[4];};
    static_assert(sizeof(Sample)==36);
    std::string source;
    std::map<int,std::string> names;
    std::array<std::vector<Sample>,3> layers;
    static int layer(const std::string& n){
        if(n.find("InSkirt")!=std::string::npos)return 1;
        if(n.find("OuterSkirt")!=std::string::npos)return 2;
        return 0;
    }
    bool read(const std::filesystem::path& file,int vertices,const TargetRig& target){
        std::ifstream input(file,std::ios::binary);
        uint32_t header[3]{};
        if(!input.read(reinterpret_cast<char*>(header),sizeof(header))||header[0]!=uint32_t(vertices)||
           header[1]>1024*1024||!header[2]||header[2]>header[0]||header[2]>200000)return false;
        std::string data(header[1],0);
        if(!input.read(data.data(),data.size()))return false;
        auto meta=nlohmann::json::parse(data);
        for(auto& row:meta){
            auto key=row.at(1).get<std::string>();
            auto it=target.find(key);
            if(it==target.end())return false;
            auto bind=row.at(2).get<RigMatrix>();
            for(int k=0;k<16;k++)if(!(std::abs(bind[k]-it->second.bind[k])<1.e-5f))return false;
            names.emplace(row.at(0).get<int>(),key);
        }
        for(uint32_t i=0;i<header[2];i++){
            Sample s{};
            if(!input.read(reinterpret_cast<char*>(&s),sizeof(s)))return false;
            for(float v:s.p)if(!(std::abs(v)<20))return false;
            float mass=0,dominant=0;int group=-1;
            for(int j=0;j<4;j++){
                auto w=s.weights[j];
                if(!(w>=0&&w<=1.001f))return false;
                if(!w)continue;
                mass+=w;
                auto& key=names.at(s.ids[j]);
                if(key.find("Skirt")!=std::string::npos&&w>dominant){dominant=w;group=layer(key);}
            }
            if(group<0||std::abs(mass-1)>.005f)return false;
            layers[group].push_back(s);
        }
        source=file.stem().string();
        return true;
    }
    bool find(const std::filesystem::path& root,int count,int bones,const TargetRig& target,const std::string& body){
        std::error_code ec;
        auto dir=root/(std::to_string(count)+"-"+std::to_string(bones));
        NativeSkirtSkin unique;
        int matches=0;
        for(std::filesystem::directory_iterator it(dir,ec),end;!ec&&it!=end;it.increment(ec)){
            if(it->path().extension()!=".skin")continue;
            try{
                NativeSkirtSkin candidate;
                if(candidate.read(it->path(),count,target)){
                    auto key=candidate.source.substr(0,candidate.source.rfind('_'));
                    if(body==key||body==key.substr(4)||body==key.substr(8)||body.find(key)!=std::string::npos){
                        *this=std::move(candidate);return true;
                    }
                    if(body.starts_with("mdl_chr_"))continue;
                    ++matches;unique=std::move(candidate);
                }
            }catch(const std::exception&){continue;}
        }
        if(matches!=1||ec)return false;
        *this=std::move(unique);return true;
    }
    struct Match {
        std::array<float,4> distance{1.e8f,1.e8f,1.e8f,1.e8f};
        std::array<const Sample*,4> samples{};
        void insert(const Sample& s,const RigPoint& p){
            float d=0;for(int k=0;k<3;k++){float x=s.p[k]-p[k];d+=x*x;}
            if(d>=distance[3])return;
            int k=3;
            for(;k>0&&d<distance[k-1];k--){distance[k]=distance[k-1];samples[k]=samples[k-1];}
            distance[k]=d;samples[k]=&s;
        }
    };
    // Nearest samples can switch abruptly between native Swing chains.
    // Relax only across sewn edges; a nearby fold need not be connected.
    static void smoothPanels(std::vector<RigWeight>& skin,const std::vector<RigPoint>& positions,
                             const std::set<std::pair<size_t,size_t>>& edges,
                             size_t fixedBegin=SIZE_MAX,float rate=.3f,int passes=2){
        if(edges.empty())return;
        for(int pass=0;pass<passes;++pass){
            struct Mix {float sum{};std::map<int,float> incoming;};
            std::vector<Mix> rows(skin.size());
            for(auto [i,j]:edges){
                float d2=0,overlap=0;
                for(int k=0;k<3;++k){
                    float d=positions[i][k]-positions[j][k];d2+=d*d;
                }
                const auto& a=skin[i];const auto& b=skin[j];
                for(int k=0;k<4;++k)for(int l=0;l<4;++l)
                    if(a.index[k]==b.index[l])overlap+=std::min(a.weight[k],b.weight[l]);
                // Retain gradual gradients, especially on long triangles.
                float gain=1.f-overlap-2.f*std::sqrt(d2);
                if(gain<=0)continue;
                auto collect=[&](Mix& m,const RigWeight& w){
                    m.sum+=gain;
                    for(int k=0;k<4;++k)if(w.weight[k]>0)m.incoming[w.index[k]]+=gain*w.weight[k];
                };
                if(i<fixedBegin)collect(rows[i],b);
                if(j<fixedBegin)collect(rows[j],a);
            }
            for(size_t i=0;i<rows.size();++i){
                auto& m=rows[i];if(!m.sum)continue;
                auto& w=skin[i];
                float scale=rate/std::max(1.f,m.sum);
                for(auto& [_,v]:m.incoming)v*=scale;
                for(int k=0;k<4;++k)if(w.weight[k]>0)
                    m.incoming[w.index[k]]+=(1.f-scale*m.sum)*w.weight[k];
                std::vector<std::pair<float,int>> sorted;
                for(auto [id,v]:m.incoming)sorted.emplace_back(v,id);
                std::sort(sorted.rbegin(),sorted.rend());sorted.resize(4);
                float total=0;for(auto [v,id]:sorted)total+=v;
                for(int k=0;k<4;++k){w.index[k]=sorted[k].second;w.weight[k]=sorted[k].first/total;}
            }
        }
    }
    // Smoothing shortens the arc over a raised thigh. Leave a tapered
    // reserve on tight panels after matching, so the extra clearance does
    // not change the choice of native layer, bone, or waistband anchor.
    struct Cuffs {
        std::map<int,std::set<RigPoint>> anchors;
        std::map<RigPoint,RigWeight> lining;
    };
    static void clearThighs(ExternalRig& rig,const std::vector<std::pair<size_t,size_t>>& panels,
                            RigPoint left,RigPoint right,const Cuffs& cuffs={},bool coupled=false){
        float unit=std::abs(left[0]-right[0])*.5f;
        // Independent SCSP panels use posed contacts. Sewn cuffs still
        // need their skin weights, and coupled ornaments keep their fit.
        if(rig.profile=="SCSP"&&!coupled&&cuffs.anchors.empty())return;
        if(unit<.025f||unit>.2f)return;
        auto fade=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3.f-2.f*x);};
        for(auto [i,j]:panels){
            auto& v=rig.parts[i].vertices[j];
            float x=v[0]-(left[0]+right[0])*.5f,z=v[2]-(left[2]+right[2])*.5f;
            float r=std::hypot(x,z)/unit;
            if(cuffs.anchors.empty()&&(r<=1.f||r>=3.4f))continue;
            float drop=((left[1]+right[1])*.5f-v[1])/unit;
            float push=.32f*fade((drop+.62f)/1.53f)*fade((4.45f-drop)/1.25f)*
                       fade((r-1.f)/.7f)*fade((3.4f-r)/1.53f);
            // A fitted lining and its outer skirt must keep their original
            // spacing. Only the sewn lining needs the additional leg drive.
            if(!cuffs.anchors.empty()&&!cuffs.lining.count(v))continue;
            for(const auto& [bone,anchors]:cuffs.anchors){
                float nearest=3.f;
                for(const auto& q:anchors){
                    if((q[0]-(left[0]+right[0])*.5f)*x<=0)continue;
                    float dx=q[0]-v[0],dy=q[1]-v[1],dz=q[2]-v[2];
                    nearest=std::min(nearest,std::sqrt(dx*dx+dy*dy+dz*dz)/unit);
                }
                float gain=.60f*fade((2.92f-nearest)/1.39f)*fade((drop+.7f)/1.8f)*
                            fade((3.75f-r)/1.46f)*fade((z/unit+.28f)/1.39f)*
                            fade(std::abs(x)/(.93f*unit))*fade((4.17f-drop)/1.39f);
                if(gain<.001f)continue;
                auto& w=rig.parts[i].skin[j];
                int slot=0;
                for(int t=0;t<4;t++){
                    if(w.index[t]==bone){slot=t;break;}
                    if(w.weight[t]<w.weight[slot])slot=t;
                }
                if(w.index[slot]!=bone){w.index[slot]=bone;w.weight[slot]=0;}
                float total=gain;
                for(auto& value:w.weight){value*=1-gain;total+=value;}
                w.weight[slot]+=gain;
                for(auto& value:w.weight)value/=total;
            }
            if(cuffs.anchors.empty()){
                v[0]+=x*(push/r);v[2]+=z*(push/r);
                continue;
            }
            // Keep the original Swing contribution dominant. Full leg
            // correction can lift the lining above the independent shell.
            auto& skin=rig.parts[i].skin[j];
            const auto& base=cuffs.lining.at(v);
            std::map<int,float> mix;
            for(int k=0;k<4;k++){
                if(base.weight[k]>0)mix[base.index[k]]+=.58f*base.weight[k];
                if(skin.weight[k]>0)mix[skin.index[k]]+=.42f*skin.weight[k];
            }
            std::vector<std::pair<float,int>> ranked;
            for(auto [bone,mass]:mix)ranked.emplace_back(mass,bone);
            std::sort(ranked.rbegin(),ranked.rend());ranked.resize(4);
            float total=0;for(auto [mass,bone]:ranked)total+=mass;
            for(int k=0;k<4;k++){
                skin.index[k]=ranked[k].second;
                skin.weight[k]=ranked[k].first/total;
            }
        }
    }
    // A thin, separately modelled lining is vulnerable to outline bleed
    // when the two sides receive different nearest-neighbour weights.
    // Accept only opposite, closely registered faces on a single material.
    static void matchLining(ExternalRig& rig,const std::vector<std::pair<size_t,size_t>>& panels,
                            const RigPlan& plan,float width){
        if(width<.025f||width>.2f)return;
        const float limit=.13f*width;
        auto sub=[](RigPoint a,const RigPoint& b){for(int i=0;i<3;i++)a[i]-=b[i];return a;};
        auto dot=[](RigPoint a,RigPoint b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
        struct Face { RigPoint centre,normal;std::array<size_t,3> ids; };
        std::map<RigPoint,std::pair<float,RigWeight>> transfer;
        std::set<RigPoint> exterior;
        std::set<std::pair<size_t,size_t>> cloth(panels.begin(),panels.end());
        for(size_t pi=0;pi<rig.parts.size();pi++){
            const auto& part=rig.parts[pi];
            const auto& x=part.vertices;
            std::multimap<float,Face> faces;
            for(size_t j=0;j+2<part.triangles.size();j+=3){
                Face f{};
                bool free=true;
                for(int k=0;k<3;k++){
                    size_t id=f.ids[k]=part.triangles[j+k];
                    if(!cloth.count({pi,id})){free=false;break;}
                    const auto& w=part.skin[id];
                    for(int l=0;l<4;l++)if(w.weight[l]>0&&plan.targets[w.index[l]].find("Skirt")==std::string::npos)
                        free=false;
                    for(int l=0;l<3;l++)f.centre[l]+=x[id][l]/3.f;
                }
                if(!free)continue;
                auto a=sub(x[f.ids[1]],x[f.ids[0]]),b=sub(x[f.ids[2]],x[f.ids[0]]);
                f.normal={a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
                float len=std::sqrt(dot(f.normal,f.normal));
                if(len<1.e-7f)continue;
                for(auto& v:f.normal)v/=len;
                auto end=faces.upper_bound(f.centre[0]+limit);
                for(auto it=faces.lower_bound(f.centre[0]-limit);it!=end;++it){
                    const auto& g=it->second;
                    auto gap=sub(f.centre,g.centre);
                    if(dot(gap,gap)>limit*limit||dot(f.normal,g.normal)>-.94f)continue;
                    RigPoint axis=f.centre;axis[1]=0;
                    float radius=std::sqrt(dot(axis,axis));
                    if(radius<width||std::abs(dot(f.normal,axis))<.5f*radius)continue;
                    bool outside=dot(axis,gap)>0;
                    for(int offset=0;offset<3;offset++){
                        float cost=0;
                        bool match=true;
                        for(int k=0;k<3;k++){
                            auto d=sub(x[f.ids[k]],x[g.ids[(offset+3-k)%3]]);
                            float sq=dot(d,d);
                            if(sq>limit*limit||dot(d,gap)<=0||std::abs(dot(d,f.normal))<.012f*width||
                               (outside?1.f:-1.f)*dot(axis,d)<=0){match=false;break;}
                            cost+=sq;
                        }
                        if(!match)continue;
                        for(int k=0;k<3;k++){
                            auto outer=f.ids[k],inner=g.ids[(offset+3-k)%3];
                            if(!outside)std::swap(outer,inner);
                            // Thicker folds need independent weights to
                            // preserve their silhouette when seen edge-on.
                            auto delta=sub(x[outer],x[inner]);
                            if(dot(delta,delta)>.06f*.06f*width*width)continue;
                            exterior.insert(x[outer]);
                            auto& best=transfer[x[inner]];
                            if(!best.first||cost<best.first)best={cost,part.skin[outer]};
                        }
                        break;
                    }
                }
                faces.emplace(f.centre[0],f);
            }
        }
        for(auto [i,j]:panels){
            auto& p=rig.parts[i];auto& v=p.vertices[j];
            auto it=transfer.find(v);
            if(it!=transfer.end()&&!exterior.count(v))p.skin[j]=it->second.second;
        }
    }
    Cuffs apply(ExternalRig& rig,const TargetRig& target,RigPlan& plan,std::map<std::string,int>& unique,
               const std::vector<std::pair<size_t,size_t>>& panels)const{
        // Group sewn corners across material splits. Keep each connected
        // panel on one original layer, including uneven In/Outer chain lengths.
        std::map<RigPoint,size_t> ids;
        std::vector<std::array<Match,3>> lookup;
        std::vector<size_t> parent;
        auto corners=panels;
        // The waistband and the lower edge of a top often have minority
        // skirt influences. Remap those too, preserving all other mass.
        std::set<std::pair<size_t,size_t>> primary(panels.begin(),panels.end());
        for(size_t i=0;i<rig.parts.size();i++){
            auto& part=rig.parts[i];
            for(size_t j=0;j<part.skin.size();j++){
                auto& w=part.skin[j];
                for(int k=0;k<4;k++)if(w.weight[k]>0&&plan.targets[w.index[k]].find("Skirt")!=std::string::npos){
                    if(!primary.count({i,j}))corners.emplace_back(i,j);
                    break;
                }
            }
        }
        for(auto [part,j]:corners){
            auto p=rig.parts[part].vertices[j];
            if(!ids.emplace(p,ids.size()).second)continue;
            parent.push_back(parent.size());
            auto& row=lookup.emplace_back();
            for(int k=0;k<3;k++)for(auto& s:layers[k])row[k].insert(s,p);
        }
        auto root=[&](size_t a){while(parent[a]!=a){parent[a]=parent[parent[a]];a=parent[a];}return a;};
        for(auto& part:rig.parts)for(size_t j=2;j<part.triangles.size();j+=3){
            size_t first=SIZE_MAX;
            for(int k=0;k<3;k++){
                auto it=ids.find(part.vertices.at(part.triangles[j-k]));
                if(it==ids.end())continue;
                if(first==SIZE_MAX)first=it->second;
                else parent[root(it->second)]=root(first);
            }
        }
        std::vector<std::array<double,3>> cost(parent.size());
        for(size_t i=0;i<lookup.size();i++)for(int k=0;k<3;k++)
            cost[root(i)][k]+=lookup[i][k].distance[0];
        std::vector<RigWeight> assigned(parent.size());
        for(size_t i=0;i<lookup.size();i++){
            auto& scores=cost[root(i)];
            int layerId=int(std::min_element(scores.begin(),scores.end())-scores.begin());
            auto& match=lookup[i][layerId];
            std::map<int,float> mix;
            for(int k=0;k<4&&match.samples[k];k++){
                const auto& s=*match.samples[k];
                for(int q=0;q<4;q++)if(s.weights[q]>0){
                    auto& key=names.at(s.ids[q]);
                    auto [it,inserted]=unique.emplace(key,int(plan.targets.size()));
                    if(inserted){plan.targets.push_back(key);plan.bones.push_back(target.at(key));}
                    mix[it->second]+=s.weights[q]/std::max(1.e-12f,match.distance[k]);
                }
                if(match.distance[k]<1.e-12f)break;
            }
            std::vector<std::pair<float,int>> sorted;
            for(auto [id,w]:mix)sorted.emplace_back(w,id);
            std::sort(sorted.rbegin(),sorted.rend());sorted.resize(4);
            float total=0;for(auto [w,id]:sorted)total+=w;
            if(!(total>0))throw std::runtime_error("Empty native skirt binding");
            for(int k=0;k<4;k++){
                assigned[i].weight[k]=sorted[k].first/total;
                assigned[i].index[k]=sorted[k].second;
            }
            ++plan.nativeLayers[layerId];
        }
        std::vector<RigPoint> positions(ids.size());
        std::vector<bool> freePanel(ids.size());
        for(const auto& [pos,id]:ids){
            positions[id]=pos;
            const auto& w=assigned[id];
            freePanel[id]=true;
            for(int k=0;k<4;++k)if(w.weight[k]>0&&plan.targets[w.index[k]].find("Skirt")==std::string::npos)
                freePanel[id]=false;
        }
        std::set<std::pair<size_t,size_t>> edges;
        for(size_t i=0;i<rig.parts.size();++i){
            const auto& part=rig.parts[i];
            for(size_t j=0;j+2<part.triangles.size();j+=3)for(int k=0;k<3;++k){
                size_t a=part.triangles[j+k],b=part.triangles[j+(k+1)%3];
                if(!primary.count({i,a})||!primary.count({i,b}))continue;
                auto u=ids.at(part.vertices[a]),v=ids.at(part.vertices[b]);
                if(u!=v&&freePanel[u]&&freePanel[v])edges.emplace(std::minmax(u,v));
            }
        }
        smoothPanels(assigned,positions,edges);
        for(auto [i,j]:corners){
            auto& part=rig.parts[i];
            auto& dest=part.skin[j];
            const auto& replacement=assigned.at(ids.at(part.vertices[j]));
            if(primary.count({i,j})){dest=replacement;continue;}
            float share=0;
            std::map<int,float> merged;
            for(int k=0;k<4;k++)if(dest.weight[k]>0){
                if(plan.targets[dest.index[k]].find("Skirt")!=std::string::npos)share+=dest.weight[k];
                else merged[dest.index[k]]+=dest.weight[k];
            }
            for(int k=0;k<4;k++)if(replacement.weight[k]>0)
                merged[replacement.index[k]]+=share*replacement.weight[k];
            std::vector<std::pair<float,int>> sorted;
            for(auto [id,w]:merged)sorted.emplace_back(w,id);
            std::sort(sorted.rbegin(),sorted.rend());sorted.resize(4);
            float sum=0;for(auto [w,id]:sorted)sum+=w;
            for(int k=0;k<4;k++){dest.index[k]=sorted[k].second;dest.weight[k]=sorted[k].first/sum;}
            ++plan.nativeTransitions;
        }
        // Relax the panel against the actual fixed side of a mixed seam.
        // Keep the leg seam separate from the panel diffusion passes.
        Cuffs supports;
        const size_t fixedBegin=assigned.size();
        using Anchor=std::tuple<RigPoint,std::array<int,4>,std::array<float,4>>;
        std::map<Anchor,size_t> anchors;
        std::set<std::pair<size_t,size_t>> cuffs;
        for(size_t i=0;i<rig.parts.size();++i){
            const auto& part=rig.parts[i];
            for(size_t j=0;j+2<part.triangles.size();j+=3)for(int k=0;k<3;++k){
                size_t a=part.triangles[j+k],b=part.triangles[j+(k+1)%3];
                if(!primary.count({i,a}))std::swap(a,b);
                if(!primary.count({i,a}))continue;
                auto u=ids.at(part.vertices[a]);
                if(!freePanel[u])continue;
                if(primary.count({i,b})&&freePanel[ids.at(part.vertices[b])])continue;
                const auto& w=part.skin[b];
                bool leg=false,valid=true;
                for(int t=0;t<4;t++)if(w.weight[t]>0){
                    const auto& key=plan.targets[w.index[t]];
                    if(key.find("UpLeg")!=std::string::npos)leg=true;
                    else if(key!="Hips"&&!key.starts_with("Spine")&&key.find("Skirt")==std::string::npos)
                        valid=false;
                }
                if(!valid)continue;
                // A minority thigh weight at a belt or on a rear pleat is
                // not a sewn cuff. Require a load-bearing upper leg anchor.
                bool supported=false;
                if(leg)for(int t=0;t<4;t++)if(w.weight[t]>.5f){
                    const auto& key=plan.targets[w.index[t]];
                    if(key=="LeftUpLeg"||key=="RightUpLeg"){
                        supports.anchors[w.index[t]].insert(part.vertices[b]);
                        supported=true;
                    }
                }
                if(leg&&!supported)continue;
                auto [it,added]=anchors.emplace(Anchor{part.vertices[b],std::to_array(w.index),std::to_array(w.weight)},assigned.size());
                if(added){assigned.push_back(w);positions.push_back(part.vertices[b]);}
                (leg?cuffs:edges).emplace(u,it->second);
            }
        }
        // Include one row of neighbours beyond the direct seam. Two
        // superimposed layers may be millimetres apart yet disconnected.
        if(!supports.anchors.empty()){
            std::set<size_t> seam;
            for(auto [u,v]:cuffs)seam.insert(u);
            for(auto u:seam)supports.lining.emplace(positions[u],assigned[u]);
            for(auto [u,v]:edges)if(v<fixedBegin){
                if(seam.count(u))supports.lining.emplace(positions[v],assigned[v]);
                if(seam.count(v))supports.lining.emplace(positions[u],assigned[u]);
            }
        }
        smoothPanels(assigned,positions,edges,fixedBegin,.48f);
        smoothPanels(assigned,positions,cuffs,fixedBegin,.46f,1);
        for(auto [i,j]:panels){
            auto& part=rig.parts[i];
            if(supports.anchors.empty()||supports.lining.count(part.vertices[j]))
                part.skin[j]=assigned.at(ids.at(part.vertices[j]));
        }
        plan.nativeSkirt=source;
        return supports;
    }
};
}
