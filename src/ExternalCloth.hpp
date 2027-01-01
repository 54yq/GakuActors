#pragma once
#include "ExternalFbx.hpp"
#include "ExternalPublish.hpp"
#include "ExternalSkirtProxy.hpp"
#include "ExternalSkirtCap.hpp"
#include "ExternalSkirtLayers.hpp"
#include "ExternalDrape.hpp"
#include "ExternalSkirtSupport.hpp"
#include "ExternalClothMath.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

namespace GakuActors {
// Collision in posed space. Never write to a carrier transform or feed a
// previous correction back into Swing. Matrices follow Unity column order.
struct ExternalCloth {
    using P=RigPoint;
    using M=RigMatrix;
    static P sub(P a,P b){for(int i=0;i<3;i++)a[i]-=b[i];return a;}
    static P add(P a,P b){for(int i=0;i<3;i++)a[i]+=b[i];return a;}
    static P mul(P a,float s){for(auto& x:a)x*=s;return a;}
    static float dot(P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
    static P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
    static P unit(P a){return mul(a,1/std::sqrt(std::max(1.e-12f,dot(a,a))));}
    static P col(const M& m,int i){return {m[i],m[i+1],m[i+2]};}
    static P point(const M& m,P p){
        return add(col(m,12),add(mul(col(m,0),p[0]),add(mul(col(m,4),p[1]),mul(col(m,8),p[2]))));
    }
    static M compose(const M& a,const M& b){
        M m{};
        for(int j=0;j<16;j+=4)for(int i=0;i<4;i++)
            for(int k=0;k<4;k++)m[i+j]+=a[i+4*k]*b[j+k];
        return m;
    }
    static P inverseVector(const M& m,P v){
        auto a=col(m,0),b=col(m,4),c=col(m,8);
        float d=dot(a,cross(b,c));
        if(!std::isfinite(d)||std::abs(d)<1.e-7f)return {};
        return mul({dot(v,cross(b,c)),dot(v,cross(c,a)),dot(v,cross(a,b))},1/d);
    }
    struct Node {P rest;RigWeight w;};
    struct Panel {
        std::vector<std::pair<size_t,size_t>> links;
        void *mesh{},*buffer{};
        size_t count{};
        // Rotate authored directions with the local collision displacement.
        // Unity still handles bone rotation. Do not bake it a second time.
        using T=std::array<float,4>;
        struct Corner {int vertex;P normal,tangent,rest{},now{};};
        struct Face {std::array<int,3> corner;};
        std::vector<Corner> corners;
        std::vector<Face> patches;
        void *normalBuffer{},*tangentBuffer{};
        // Worker-owned staging. Only linked corners participate in patches.
        ExternalPublish publish;
        std::vector<P> stagedPositions,stagedNormals;
        std::vector<T> stagedTangents;
        template<class Nodes> void stage(const Nodes& nodes,const std::vector<P>& offsets){
            stagedPositions.resize(count);
            for(auto [j,i]:links)stagedPositions[j]=add(nodes[i].rest,offsets[i]);
            if(!normalBuffer||patches.empty())return;
            stagedNormals.resize(count);
            if(tangentBuffer)stagedTangents.resize(count);
            updateFrames(stagedPositions.data(),stagedNormals.data(),
                         tangentBuffer?stagedTangents.data():nullptr,false);
        }
        void copyFrames(P* normals,T* tangents)const{
            for(const auto& c:corners){
                const auto i=c.vertex;
                normals[i]=stagedNormals[i];
                // Preserve Unity's tangent handedness, including mirrored UVs.
                if(tangents)for(int k=0;k<3;++k)tangents[i][k]=stagedTangents[i][k];
            }
        }
        const void *setNormals{},*setTangents{};
        void prepareFrames(const ExternalPart& part,const std::vector<P>& normals,const std::vector<T>& tangents){
            if(links.empty()||!corners.empty())return;
            std::vector<int> slot(count,-1);
            for(auto [j,_]:links){
                if(slot.at(j)>=0)continue;
                slot[j]=int(corners.size());
                auto t=tangents.empty()?T{}:tangents.at(j);
                corners.push_back({int(j),normals.at(j),{t[0],t[1],t[2]}});
            }
            const auto& tri=part.triangles;
            for(size_t i=0;i+2<tri.size();i+=3){
                int a=tri[i],b=tri[i+1],c=tri[i+2];
                if(slot[a]<0||slot[b]<0||slot[c]<0)continue;
                auto u=sub(part.vertices[b],part.vertices[a]),v=sub(part.vertices[c],part.vertices[a]);
                auto g=cross(u,v);
                if(dot(g,g)<1.e-18f)continue;
                auto& f=patches.emplace_back(Face{{slot[a],slot[b],slot[c]}});
                for(auto j:f.corner)corners[j].rest=add(corners[j].rest,g);
            }
        }
        // Expanded render meshes may have three independent corner slots
        // per triangle. They share a rotation, never the authored vectors.
        std::vector<P> patchBases;
        std::vector<int> boundary;
        static P frameUnit(P v){return mul(v,1/std::sqrt(std::max(1.e-19f,dot(v,v))));}
        bool cacheRenderFrames(){
            patchBases.clear();boundary.clear();
            if(!normalBuffer||patches.empty()||corners.empty())return false;
            std::vector<unsigned char> used(corners.size()),output(count);
            for(const auto& f:patches)for(int i:f.corner){
                if(size_t(i)>=corners.size()||used[i])return false;
                const auto& c=corners[i];
                if(size_t(c.vertex)>=count||output[c.vertex]||
                   std::memcmp(&c.rest,&corners[f.corner[0]].rest,sizeof(P)))return false;
                used[i]=output[c.vertex]=1;
            }
            for(size_t i=0;i<corners.size();++i)if(!used[i]){
                const auto& c=corners[i];
                if(size_t(c.vertex)>=count||output[c.vertex]||c.rest!=P{})return false;
                boundary.push_back(int(i));
            }
            patchBases.reserve(patches.size());
            for(const auto& f:patches)patchBases.push_back(frameUnit(corners[f.corner[0]].rest));
            return true;
        }
        void updateFrames(const P* vertices,P* normals,T* tangents,bool restore){
            auto faceNormal=[&](const Face& f){
                auto [a,b,c]=f.corner;
                auto origin=vertices[corners[a].vertex];
                return cross(sub(vertices[corners[b].vertex],origin),sub(vertices[corners[c].vertex],origin));
            };
            auto rotation=[&](P a,P b){
                auto axis=cross(a,b);
                float cosine=std::clamp(dot(a,b),-1.f,1.f);
                const bool fixed=restore||cosine>.999999f||dot(a,a)<.99f||dot(b,b)<.99f;
                return [=](P v){
                    if(fixed)return v;
                    if(cosine<-.9999f)return mul(v,-1);
                    return unit(add(add(mul(v,cosine),cross(axis,v)),mul(axis,dot(axis,v)/(1+cosine))));
                };
            };
            auto write=[&](const Corner& c,const auto& rotate){
                normals[c.vertex]=rotate(c.normal);
                if(tangents){
                    auto t=rotate(c.tangent);
                    for(int i=0;i<3;++i)tangents[c.vertex][i]=t[i];
                }
            };
            if(!restore&&!patchBases.empty()&&patchBases.size()==patches.size()){
                for(size_t i=0;i<patches.size();++i){
                    const auto& f=patches[i];
                    auto g=add(P{},faceNormal(f));
                    auto rest=patchBases[i],now=frameUnit(g);
#if defined(_M_X64) || defined(__SSE2__)
                    // Only the distinct corner slots proved by cacheRenderFrames
                    // can share a batch. Preserve the scalar exceptional cases.
                    float cosine=std::clamp(dot(rest,now),-1.f,1.f);
                    if(cosine>=-.9999f&&cosine<=.999999f&&dot(rest,rest)>=.99f&&dot(now,now)>=.99f){
                        ClothMath::FrameRotation batch(cross(rest,now),cosine);
                        auto& a=corners[f.corner[0]];
                        auto& b=corners[f.corner[1]];
                        auto& c=corners[f.corner[2]];
                        a.now=b.now=c.now=g;
                        batch.write(normals,a,b,c,&Corner::normal);
                        if(tangents)batch.write(tangents,a,b,c,&Corner::tangent);
                        continue;
                    }
#endif
                    auto rotate=rotation(rest,now);
                    for(int j:f.corner){
                        corners[j].now=g;
                        write(corners[j],rotate);
                    }
                }
                for(int j:boundary){
                    corners[j].now={};
                    write(corners[j],[](P v){return v;});
                }
                return;
            }
            for(auto& c:corners)c.now={};
            if(!restore)for(const auto& f:patches){
                auto g=faceNormal(f);
                for(int j:f.corner)corners[j].now=add(corners[j].now,g);
            }
            for(auto& c:corners)write(c,rotation(frameUnit(c.rest),frameUnit(c.now)));
        }
    };
    ExternalSkirtProxy proxy;
    ExternalSkirtLayers skirtLayers;
    ExternalDrape drape;
    std::vector<Panel> parts;
    std::vector<Node> legs,cloth;
    std::vector<std::array<size_t,3>> faces;
    struct Altitude {float t,height2,weight;};
    std::vector<Altitude> altitudes;
    std::vector<P> radial;
    std::vector<std::array<size_t,3>> caps;
    bool shortWrap{};
    std::vector<int> outward;
    std::vector<std::pair<size_t,size_t>> edges;
    std::vector<P> body;
    std::vector<M> skin,blend,bind;
    std::vector<P> posed,offset;
    std::set<int> used;
    std::vector<void*> handles;
    const void *read{},*write{};
    int hip=-1,left=-1,right=-1;
    P center{};
    size_t ticks{},contacts{},uploads{},limited{};
    float peak{};
    float pmxHipWidth{};
    bool sourceContact{};
    // A common rigid skin transform cannot close any authored gap. Test
    // only this solver's palette, so an arm gesture cannot inflate a skirt.
    // Matrix products in Unity can differ by a few float32 rounding steps.
    bool rigidRest()const{
        if(!sourceContact||used.empty())return false;
        const auto& root=skin.at(*used.begin());
        auto x=col(root,0),y=col(root,4),z=col(root,8);
        float l=dot(x,x);
        if(!(l>.0001f&&l<10000&&dot(cross(x,y),z)>0))return false;
        for(float error:{dot(x,y),dot(x,z),dot(y,z),dot(y,y)-l,dot(z,z)-l})
            if(!(std::abs(error)<=.00001f*l))return false;
        for(int k:used){
            const auto& m=skin.at(k);
            for(int j=0;j<16;++j)if(!(std::abs(m[j]-root[j])<=.000002f))return false;
        }
        return true;
    }
    // Bound inverse-skin amplification relative to the carrier. Retain
    // small corrections exactly, then approach the limit continuously.
    float limitCorrection(float length,size_t i)const{
        if(!pmxHipWidth)return std::min(length,std::clamp(.25f+std::abs(cloth[i].rest[1]-center[1]),.26f,.38f));
        float drop=std::max(0.f,center[1]-cloth[i].rest[1]);
        float radius=pmxHipWidth*(.33f+.45f*std::clamp(drop/(2*pmxHipWidth),0.f,1.f));
        if(length<=.5f*radius)return length;
        return .5f*radius*(1+std::tanh(2*length/radius-1));
    }
    bool failed{};
    M matrix(const RigWeight& w)const{
        M m{};
        for(int k=0;k<4;k++)if(w.weight[k]>0){
            const auto& a=skin[w.index[k]];
            for(int i=0;i<16;i++)m[i]+=w.weight[k]*a[i];
        }
        return m;
    }
    // Pair nearby facing-away surfaces in bind space. Limiting each
    // triangle's strain alone cannot keep a lining behind its outer layer.
    struct LayerPair {size_t inner,outer; P normal;};
    std::vector<LayerPair> layers;
    void pairLayers(const ExternalRig& rig){
        std::vector<P> dirs(cloth.size());
        for(size_t k=0;k<parts.size();++k){
            const auto& sourceNormals=rig.parts[k].normals;
            for(auto [corner,i]:parts[k].links)
                if(corner<sourceNormals.size())dirs[i]=add(dirs[i],sourceNormals[corner]);
        }
        using Key=std::array<int,3>;
        constexpr float radius=.008f;
        auto key=[](P p){return Key{int(std::floor(p[0]/radius)),int(std::floor(p[1]/radius)),int(std::floor(p[2]/radius))};};
        std::map<Key,std::vector<size_t>> buckets;
        std::vector<float> facing(cloth.size());
        for(size_t i=0;i<cloth.size();++i){
            dirs[i]=unit(dirs[i]);
            auto r=sub(cloth[i].rest,center);r[1]=0;
            facing[i]=dot(unit(r),dirs[i]);
            if(std::abs(facing[i])>.45f)buckets[key(cloth[i].rest)].push_back(i);
        }
        std::set<std::pair<size_t,size_t>> links;
        for(size_t i=0;i<cloth.size();++i){
            if(std::abs(facing[i])<=.45f)continue;
            auto [x,y,z]=key(cloth[i].rest);
            float best=radius*radius;
            size_t match=SIZE_MAX;
            for(int a=x-1;a<=x+1;++a)for(int b=y-1;b<=y+1;++b)for(int c=z-1;c<=z+1;++c){
                auto it=buckets.find({a,b,c});if(it==buckets.end())continue;
                for(auto j:it->second){
                    if(facing[i]*facing[j]>=0||dot(dirs[i],dirs[j])>-.85f)continue;
                    auto d=sub(cloth[i].rest,cloth[j].rest);
                    float d2=dot(d,d),depth=dot(d,dirs[i]);
                    if(d2>=best||depth<.0002f||depth*depth<.4f*d2)continue;
                    best=d2;match=j;
                }
            }
            if(match!=SIZE_MAX)links.emplace(facing[i]<0?i:match,facing[i]<0?match:i);
        }
        for(auto [i,j]:links)layers.push_back({i,j,dirs[j]});
    }
    void preserveLayers(){
        for(auto [inner,outer,normal]:layers){
            // Keep the inner collision result. Carry only excess movement
            // outwards to the cover, preserving its tangential freedom.
            auto d=sub(posed[outer],posed[inner]);
            auto& m=blend[outer];
            auto n=unit(sub(point(m,normal),col(m,12)));
            float gap=dot(d,n);
            // Already crossed before contact: repairLining handles the final surface.
            if(gap<=0)continue;
            float excess=dot(sub(offset[inner],offset[outer]),n)-.1f*gap;
            if(excess>0)offset[outer]=add(offset[outer],mul(n,excess));
        }
    }
    // A thin lining may cross the cover during skinning, or slide through
    // it as a leg lifts both panels. The bone-space normal alone then
    // fails to describe the slope of the displaced cloth. Keep this map
    // separate from layers: those pairs also determine render topology.
    struct LiningPoint {
        size_t inner,outer;
        P normal;
        float thickness;
        std::vector<std::array<size_t,2>> fan;
    };
    struct LiningEdge {
        size_t a,b,c,outer,end;
        float t,thickness;
    };
    std::vector<LiningPoint> liningPoints;
    std::vector<LiningEdge> liningEdges;
    void prepareLining(){
        liningPoints.clear();liningEdges.clear();
        if(layers.empty())return;
        std::vector<std::vector<size_t>> incident(cloth.size());
        for(size_t f=0;f<faces.size();++f)for(auto i:faces[f])incident[i].push_back(f);
        std::vector<bool> inside(cloth.size()),outside(cloth.size());
        for(auto& pair:layers){inside[pair.inner]=true;outside[pair.outer]=true;}
        std::map<size_t,LiningEdge> bridges;
        for(auto [i,j,n]:layers){
            const auto p=cloth[i].rest;
            const float thickness=dot(sub(cloth[j].rest,p),n);
            if(!(thickness>0))continue;
            LiningPoint point{i,j,n,thickness,{}};
            for(auto f:incident[i]){
                auto [a,b,c]=faces[f];
                if(b==i)std::swap(a,b);
                if(c==i)std::swap(a,c);
                if(outside[b]||outside[c])continue;
                auto normal=unit(cross(sub(cloth[b].rest,p),sub(cloth[c].rest,p)));
                if(std::abs(dot(n,normal))<.5f)continue;
                if(dot(normal,n)<0){std::swap(b,c);normal=mul(normal,-1);}
                point.fan.push_back({b,c});
                // At a change of tessellation the cover can have a vertex
                // opposite the interior of a lining edge. Only connect
                // neighbouring sheets anchored by two existing pairs.
                if(inside[b]==inside[c])continue;
                size_t end=inside[b]?c:b;
                auto edge=sub(cloth[end].rest,p);
                float length2=dot(edge,edge);
                if(length2<1.e-12f)continue;
                for(auto g:incident[j]){
                    auto face=faces[g];
                    if(outside[face[0]]+outside[face[1]]+outside[face[2]]!=2)continue;
                    auto k=*std::find_if(face.begin(),face.end(),[&](size_t v){return !outside[v];});
                    if(inside[k]||k==end)continue;
                    auto d=sub(cloth[k].rest,p);
                    float t=dot(d,edge)/length2;
                    if(t<=0||t>=1)continue;
                    auto gap=sub(d,mul(edge,t));
                    float dist=std::sqrt(dot(gap,gap));
                    if(dist>=.008f||dist<.0002f||dot(gap,normal)<.85f*dist)continue;
                    auto it=bridges.find(k);
                    if(it==bridges.end()||dist<it->second.thickness)
                        bridges[k]={i,b,c,k,end,t,dist};
                }
            }
            if(!point.fan.empty())liningPoints.push_back(std::move(point));
        }
        for(auto& [_,e]:bridges)liningEdges.push_back(e);
    }
    std::vector<float> crossing;
    bool repairLining(){
        if(liningPoints.empty())return false;
        auto at=[&](size_t i){return add(posed[i],offset[i]);};
        auto axis=[&](const LiningPoint& p){
            auto& m=blend[p.outer];
            return unit(sub(point(m,p.normal),col(m,12)));
        };
        // Only an existing layer inversion can start a correction. Spread
        // its budget over the two triangles of a neighbouring quad.
        crossing.assign(cloth.size(),0.f);
        bool active=false;
        for(auto& p:liningPoints){
            float d=-dot(sub(at(p.outer),at(p.inner)),axis(p));
            if(!(d>0))continue;
            active=true;
            auto mark=[&](size_t i){crossing[i]=std::max(crossing[i],d);};
            mark(p.inner);
            for(auto [b,c]:p.fan){mark(b);mark(c);}
        }
        if(!active)return false;
        auto lift=[&](size_t j,P inner,P n,float thickness,float depth){
            float gap=dot(sub(at(j),inner),n);
            if(!(gap<0))return;
            // A surface turned almost edge-on to the bone normal can
            // have a larger local error. Bound the affected neighbourhood.
            // Ramp the requested clearance up from zero at first contact.
            float amount=std::min(thickness*scale,-gap)-gap;
            offset[j]=add(offset[j],mul(n,std::min(amount,3*depth)));
        };
        for(auto& p:liningPoints){
            float depth=crossing[p.inner];
            for(auto [b,c]:p.fan)depth=std::max({depth,crossing[b],crossing[c]});
            if(!depth)continue;
            P centre=at(p.inner),sum{};
            for(auto [b,c]:p.fan)
                sum=add(sum,cross(sub(at(b),centre),sub(at(c),centre)));
            auto n=unit(sum),out=axis(p);
            if(dot(n,out)<=0)continue;
            // Preserve the old separation axis as well as the actual fold.
            lift(p.outer,centre,n,p.thickness,depth);
            lift(p.outer,centre,out,p.thickness,depth);
        }
        for(auto [i,b,c,k,end,t,h]:liningEdges){
            float depth=std::max({crossing[i],crossing[b],crossing[c]});
            if(!depth)continue;
            auto a=at(i),u=sub(at(b),a),v=sub(at(c),a);
            lift(k,add(a,mul(end==b?u:v,t)),unit(cross(u,v)),h,depth);
        }
        return true;
    }
    // Select a single contact solver after the native skin was bound.
    // Swing still provides every matrix. Never add two offset streams.
    bool prepareNativeWrap(const ExternalRig& rig,const RigPlan& plan){
        if(plan.nativeSkirt.empty()||rig.profile!="SCSP"||!plan.drapes.ornaments.empty())return false;
        prepare(rig,plan);
        if(shortWrap&&!used.empty())return true;
        *this=ExternalCloth{};
        return false;
    }
    void prepare(const ExternalRig& rig,const RigPlan& plan){
        sourceContact=rig.profile=="PMX"&&plan.pmxSource;
        parts.resize(rig.parts.size());
        auto find=[&](const char* key){
            auto it=std::find(plan.targets.begin(),plan.targets.end(),key);
            return it==plan.targets.end()?-1:int(it-plan.targets.begin());
        };
        hip=find("Hips");left=find("LeftUpLeg");right=find("RightUpLeg");
        if(hip<0||left<0||right<0)return;
        auto pivot=[&](int i){auto& b=plan.bones.at(i).bind;return inverseVector(b,mul(col(b,12),-1));};
        center=mul(add(pivot(left),pivot(right)),.5f);
        if(rig.profile=="PMX"){
            auto width=sub(pivot(left),pivot(right));
            pmxHipWidth=std::clamp(std::sqrt(dot(width,width)),.08f,.22f);
        }
        ExternalDrape::Pieces pieces(parts.size());
        std::map<size_t,std::vector<bool>> overlaid;
        std::map<P,size_t> sewn;
        std::map<P,size_t> samples;
        std::set<std::pair<size_t,size_t>> segments;
        for(size_t i=0;i<parts.size();i++){
            auto& src=rig.parts[i];auto& dst=parts[i];
            dst.count=src.vertices.size();
            pieces[i]=ExternalDrape::classify(src,plan);
            std::vector<size_t> ids(dst.count,SIZE_MAX);
            std::vector<size_t> legIds(dst.count,SIZE_MAX);
            for(size_t j=0;j<dst.count;j++){
                auto v=src.vertices[j];auto w=src.skin.at(j);
                float h=center[1]-v[1];
                // A long authored panel may run below the leg sample band.
                // Cutting it at the calf would leave its last row pinned.
                if(h<-.09f||(h>.65f&&(rig.profile=="PMX"||!plan.panels.contains(v))))continue;
                float thigh=0,skirt=0;
                for(int k=0;k<4;k++)if(w.weight[k]>0){
                    auto& name=plan.targets.at(w.index[k]);
                    if(name.ends_with("UpLeg")||name=="LeftLeg"||name=="RightLeg")thigh+=w.weight[k];
                    if(name.find("Skirt")!=std::string::npos)skirt+=w.weight[k];
                }
                const bool owned=pieces[i].owns(j);
                // Native weight diffusion can reach a cuff or a shirt.
                // Only authored panel corners may take a contact offset.
                const bool panel=plan.panels.count(v)||(plan.nativeSkirt.empty()&&skirt>.05f&&thigh<=.55f);
                if(owned&&panel&&plan.drapes.overlays.contains(pieces[i].tags[j])){
                    auto& claims=overlaid[i];
                    if(claims.empty())claims.resize(dst.count);
                    claims[j]=true;
                }
                if(!owned&&panel){
                    auto [it,fresh]=sewn.emplace(v,cloth.size());
                    if(fresh)cloth.push_back({v,w});
                    ids[j]=it->second;dst.links.emplace_back(j,it->second);
                }else if(thigh>.55f){
                    auto [it,fresh]=samples.emplace(v,legs.size());
                    if(fresh)legs.push_back({v,w});
                    legIds[j]=it->second;
                }
            }
            for(size_t j=2;j<src.triangles.size();j+=3){
                for(int k=0;k<3;k++){
                    auto u=legIds.at(src.triangles[j-2+k]),v=legIds.at(src.triangles[j-2+(k+1)%3]);
                    if(u!=SIZE_MAX&&v!=SIZE_MAX&&u!=v)segments.insert(std::minmax(u,v));
                }
                auto a=ids.at(src.triangles[j-2]),b=ids.at(src.triangles[j-1]),c=ids.at(src.triangles[j]);
                if(a!=SIZE_MAX&&b!=SIZE_MAX&&c!=SIZE_MAX)faces.push_back({a,b,c});
            }
        }
        auto restorePanels=[&]{
            // A rejected mount must not take corners out of the original
            // garment. Retry once without the extra overlay candidates.
            auto plain=plan;
            std::erase_if(plain.drapes.ornaments,[&](const auto& p){
                return plan.drapes.overlays.contains(p.second.first);
            });
            plain.drapes.overlays.clear();
            bool moving=continuous;
            *this=ExternalCloth{};
            continuous=moving;
            prepare(rig,plain);
        };
        if(legs.empty()||cloth.empty()){
            if(!legs.empty()&&!overlaid.empty())restorePanels();
            return;
        }
        if(rig.profile!="PMX")ExternalSkirtBend::sew(*this);
        pairLayers(rig);
        ExternalSkirtCap::separate(*this,rig.profile=="SCSP"&&plan.drapes.ornaments.empty());
        // A short wrap has little room between its fixed waist and hem.
        // Verify coverage around both legs in the fitted rest frame.
        if(rig.profile=="SCSP"&&!faces.empty()&&plan.drapes.ornaments.empty()){
            auto width=sub(pivot(left),pivot(right));
            float span=std::sqrt(dot(width,width)),longest=0;
            unsigned sectors=0;
            for(auto& node:cloth){
                auto p=sub(node.rest,center);
                longest=std::max(longest,-p[1]);
                if(p[1]>0||std::hypot(p[0],p[2])<span*.5f)continue;
                int sector=int(std::round(std::atan2(p[2],p[0])*8.f/3.14159265f));
                sectors|=1u<<((sector+16)%16);
            }
            shortWrap=span>.01f&&longest<span*1.25f&&sectors==0xffff;
        }

        prepareLining();
        skirtLayers.prepare(rig,*this);
        drape.prepare(rig,plan,*this,pieces);
        for(auto& [i,claims]:overlaid){
            for(auto [j,k]:parts[i].links)claims[j]=false;
            if(std::find(claims.begin(),claims.end(),true)!=claims.end()){
                restorePanels();
                return;
            }
        }
        // A pleat usually stays near its rest sector. Try this separating
        // plane first, falling back to the full search for contacts.
        for(auto ids:faces){
            P r{};
            for(auto i:ids)r=add(r,sub(cloth[i].rest,center));
            outward.push_back((N+int(std::round(std::atan2(r[2],r[0])*N/6.2831853f)))%N);
            r[1]=0;radial.push_back(unit(r));
        }
        edges.assign(segments.begin(),segments.end());body.resize(legs.size());
        used={hip,left,right};
        for(auto list:{&legs,&cloth})for(auto& n:*list)
            for(int k=0;k<4;k++)if(n.w.weight[k]>0)used.insert(n.w.index[k]);
        skin.resize(plan.bones.size());handles.resize(skin.size());
        posed.resize(cloth.size());offset.resize(cloth.size());blend.resize(cloth.size());
    }
    // A closed skirt must span both thighs. Build support planes from the
    // current skinned leg surfaces in overlapping slices, including open rims.
    static constexpr int N=24,B=44;
    struct Slice {std::array<float,N> support;bool valid{};};
    std::array<Slice,B> hull{};
    std::array<P,N> normals{};
    P origin{},down{};
    float scale{};
    float level(P v)const{return dot(v,down)/(.02f*scale)+6;}
    static const std::array<P,N>& directions(){
        static const auto table=[]{
            std::array<P,N> out{};
            for(int i=0;i<N;i++){float a=6.2831853f*i/N;out[i]={std::cos(a),0,std::sin(a)};}
            return out;
        }();
        return table;
    }
    // A shared low-resolution displacement field keeps folds and UV seams
    // together. Interpolate in the posed carrier frame, before inverse skinning.
    static constexpr int W=10;
    struct Stencil {int base;float weights[8];};
    std::vector<Stencil> stencil;
    std::vector<P> grid;
    static constexpr int jump[8]={0,1,W,W+1,W*W,W*W+1,W*W+W,W*W+W+1};
    void seed(P x,P z){
        grid.assign(W*W*W,P{});stencil.resize(posed.size());
        for(size_t i=0;i<posed.size();i++){
            auto& s=stencil[i];auto v=posed[i];
            P t={dot(v,x),dot(v,down),dot(v,z)};
            s.base=0;
            for(int k=0,step=1;k<3;k++,step*=W){
                float f=t[k]/(.115f*scale)+(k==1?2.5f:4.5f);
                if(!std::isfinite(f))throw std::runtime_error("Invalid cloth pose");
                f=std::clamp(f,0.f,W-1.001f);
                s.base+=step*int(f);t[k]=f-int(f);
            }
            for(int k=0;k<8;k++)s.weights[k]=(k&1?t[0]:1-t[0])*(k&2?t[1]:1-t[1])*(k&4?t[2]:1-t[2]);
        }
    }
    P field(size_t i)const{
        auto& s=stencil[i];
#if defined(_M_X64) || defined(__SSE2__)
        return ClothMath::field(grid,s,jump);
#else
        P d{};
        for(int k=0;k<8;k++)d=add(d,mul(grid[s.base+jump[k]],s.weights[k]));
        return d;
#endif
    }
    // A grid sweep samples shared vertices multiple times. Only push()
    // can change the field inside a sweep. Never reuse across sweeps,
    // relaxation steps, local projections or poses.
    struct FieldSample {P point; float height; unsigned stamp;};
    std::vector<FieldSample> samples;
    unsigned sampleStamp{};
    void beginFieldSweep(){
        if(samples.size()!=posed.size())samples.resize(posed.size());
        invalidateField();
    }
    void invalidateField(){
        if(++sampleStamp==0){
            for(auto& s:samples)s.stamp=0;
            ++sampleStamp;
        }
    }
    float sampleField(size_t i,P& point){
        auto& s=samples[i];
        if(s.stamp!=sampleStamp){
            s.point=add(posed[i],field(i));
            s.height=level(s.point);
            s.stamp=sampleStamp;
        }
        point=s.point;
        return s.height;
    }
    void push(size_t i,P delta){
        invalidateField();
        auto& s=stencil[i];float sum=0;
        for(auto w:s.weights)sum+=w*w;
        for(int k=0;k<8;k++){
            auto& d=grid[s.base+jump[k]];
            d=add(d,mul(delta,s.weights[k]/sum));
        }
    }
    // Each slice range has a fixed support during one pose. Extend in the
    // original low-to-high order, including empty slices and tied maxima.
    using Support=std::array<float,N>;
    std::vector<Support> ranges;
    static constexpr int rangeIndex(int lo,int hi){return hi*(hi+1)/2+lo;}
    void buildRanges(){
        ranges.resize(B*(B+1)/2);
        for(int hi=0;hi<B;++hi){
            ranges[rangeIndex(hi,hi)]=hull[hi].support;
            for(int lo=0;lo<hi;++lo){
                auto& dest=ranges[rangeIndex(lo,hi)];
                auto& prev=ranges[rangeIndex(lo,hi-1)];
                for(int k=0;k<N;++k)dest[k]=std::max(prev[k],hull[hi].support[k]);
            }
        }
    }
    // A face can be skipped only when none of its vertices were written
    // during or since the previous pass of the same constraint. Mark writes
    // immediately so later faces still see every in-place correction.
    using FaceIds=std::array<size_t,3>;
    std::vector<unsigned> lastWrite;
    struct Visit {
        unsigned* writes;
        unsigned previous,current;
        bool skip(const FaceIds& f)const{
            return previous&&std::max({writes[f[0]],writes[f[1]],writes[f[2]]})<previous;
        }
        void touch(const FaceIds& f)const{
            if(writes)for(auto i:f)writes[i]=current;
        }
    };
    // Only the running skirt worker owns history. Single-pose replays reset it.
    std::vector<P> lastField;
    std::vector<P> lastBody;
    // Preserve a one-to-one slope across adjacent 2 cm rings. Adding
    // conservative support is safe on both sides of a sparse knee edge.
    // An open end (or a missing slice) is not a new collision surface.
    void bridgeSupport(){
        auto extend=[&](int dst,int src){
            if(!hull[dst].valid||!hull[src].valid)return;
            for(int k=0;k<N;++k)
                hull[dst].support[k]=std::max(hull[dst].support[k],hull[src].support[k]-.02f*scale);
        };
        for(int j=1;j<B;++j)extend(j,j-1);
        for(int j=B-2;j>=0;--j)extend(j,j+1);
    }
    float releaseResponse(float response)const{
        float length2=0;
        for(auto v:lastField)length2=std::max(length2,dot(v,v));
        if(length2<=1.e-6f)return 0;
        // On a clear pose, shorten the nearly stationary tail. This
        // voluntary return step is smaller than the contact margin and
        // never removes more than half the field at once.
        return std::max(response,std::min(.5f,.0075f/std::sqrt(length2)));
    }
    // Body-space offsets let the previous contact follow a moving or
    // turning carrier. lastField is the history token for the whole solve.
    std::vector<P> lastResidual;
    void resetHistory(){
        lastField.clear();
        lastBody.clear();
        lastResidual.clear();
    }
    static P followContact(P prev,P now,float response,bool panel){
        auto move=sub(now,prev);
        float approach;
        if(panel){
            // Flipping the knee slope reverses vertical sliding without
            // bringing the leg closer. Only growing lateral pressure can
            // accelerate the response. Leave hard contacts to separate().
            auto radius=[](P v){return std::sqrt(v[0]*v[0]+v[2]*v[2]);};
            approach=radius(now)-radius(prev);
        }else approach=dot(move,now)/(std::sqrt(dot(now,now))+.0001f);
        float delta=std::clamp((approach-.003f)/.025f,0.f,1.f);
        float gain=response+(1-response)*delta*delta*(3-2*delta);
        if(!panel)return add(prev,mul(move,gain));
        // Bound only the extra push, below the spacing of two samples.
        gain=response+std::min(gain-response,.017f/(std::sqrt(dot(move,move))+.0001f));
        // Remove stale upward lift only. Keep horizontal leg guards and
        // downward motion intact. The body frame has positive Y down.
        float vertical=response;
        if(prev[1]<0 && now[1]==0){
            constexpr float radius2=.006f*.006f;
            vertical+=std::max(0.f,.40f-response)*(radius2/(radius2+dot(prev,prev)));
        }
        return add(prev,P{gain*move[0],vertical*move[1],gain*move[2]});
    }
    bool continuous{};
    void solve(){solvePose<true>();}
    template<bool Cache> void solvePose(){
        if(used.empty())return;
        ++ticks;contacts=0;
        auto& h=skin[hip];
        scale=std::sqrt(dot(col(h,4),col(h,4)));
        if(!(scale>.01f&&scale<100))throw std::runtime_error("Invalid carrier scale");
        origin=point(h,center);
        down=unit(mul(add(mul(col(h,4),2),add(col(skin[left],4),col(skin[right],4))),-1));
        auto x=unit(cross(col(h,8),down));
        auto z=unit(cross(down,x));
        if(dot(x,x)<.9f||dot(z,z)<.9f)throw std::runtime_error("Invalid cloth frame");
        for(int k=0;k<N;k++)normals[k]=add(mul(x,directions()[k][0]),mul(z,directions()[k][2]));
        for(auto& s:hull){s.valid=false;s.support.fill(-1.e6f);}
#if defined(_M_X64) || defined(__SSE2__)
        const ExternalSkirtSupport<N> planes(normals);
#endif
        auto projectSlice=[&](Slice& slice,P p){
            slice.valid=true;
#if defined(_M_X64) || defined(__SSE2__)
            // MAXPS returns its second argument on a tie, as required
            // for std::max(previous,projection) with signed zero.
            for(int k=0;k<N;k+=4){
                auto q=planes.axes[k/4].project(p);
                auto out=&slice.support[k];
                _mm_storeu_ps(out,_mm_max_ps(q,_mm_loadu_ps(out)));
            }
#else
            for(int k=0;k<N;k++)slice.support[k]=std::max(slice.support[k],dot(p,normals[k]));
#endif
        };
        auto sample=[&](P v){
            float t=level(v);if(!(t>=0&&t<B))return;
            int j=int(t);
            for(int i=j;i<=std::min(B-1,j+1);i++){
                projectSlice(hull[i],v);
            }
        };
        for(size_t i=0;i<legs.size();i++){
            auto& n=legs[i];
            body[i]=sub(point(matrix(n.w),n.rest),origin);
            sample(body[i]);
        }
        // Include long triangle edges across sparse skin rings. Sampling
        // only vertices leaves holes between the hip rim and the knee.
        for(auto [a,b]:edges){
            auto u=body[a],v=body[b];
            float s=level(u),t=level(v);
            if(!(std::abs(s-t)>.8f))continue;
            for(float j=std::max(0.f,std::ceil(std::min(s,t)));j<std::min(float(B),std::max(s,t));j+=1){
                auto p=add(u,mul(sub(v,u),(j-s)/(t-s)));
                projectSlice(hull[int(j)],p);
            }
        }
        for(size_t i=0;i<cloth.size();i++){
            blend[i]=matrix(cloth[i].w);
            posed[i]=sub(point(blend[i],cloth[i].rest),origin);
        }
        const bool panel=continuous&&!pmxHipWidth;
        // Rebuild the current posed geometry even on a return to rest.
        // PublishCloth must still upload cleared offsets after motion.
        if(rigidRest()){
            resetHistory();
            std::fill(offset.begin(),offset.end(),P{});
            return;
        }
        if constexpr(Cache)buildRanges();
        const Support* bounds=Cache?ranges.data():nullptr;
        // Measure leg motion in the body frame, independent of world movement.
        float response=1;
        if(continuous&&!body.empty()){
            float moved=0;
            for(size_t i=0;i<body.size();++i){
                auto p=body[i];
                P now={dot(p,x)/scale,dot(p,down)/scale,dot(p,z)/scale};
                if(i<lastBody.size()){
                    auto delta=sub(now,lastBody[i]);moved+=dot(delta,delta);
                    lastBody[i]=now;
                }else lastBody.push_back(now);
            }
            if(lastField.size()==W*W*W)response=std::clamp(.12f+std::sqrt(moved/body.size())*7,.12f,1.f);
        }
        const bool carry=panel&&response<1.f;
        seed(x,z);
        for(int pass=0;pass<5;pass++){
            if(!separate(false,.008f,{},bounds)&&pass==0){
                std::fill(offset.begin(),offset.end(),P{});
                // A newly clear grid still has to release its old lift.
                // Once below 1 mm the normal free-panel path takes over.
                if(carry){
                    response=releaseResponse(response);
                    if(response>0)break;
                }
                lastField.clear();lastResidual.clear();
                if(repairLayers())finishLayers(true);
                drape.solve(*this);
                return;
            }
            // Detect first contact on the measured leg, not on its
            // slope extension. The remaining sweeps can then bridge
            // sparse samples without waking a freely hanging panel.
            if(!pass&&panel)bridgeSupport();
            for(int it=0;it<3;it++)for(int j=0;j<W*W*W;j++){
                for(int step:{1,W,W*W}){
                    if((j/step)%W==W-1)continue;
                    auto& a=grid[j];auto& b=grid[j+step];
                    auto d=sub(a,b);float d2=dot(d,d);
                    float maxDelta=.057f*scale;
                    if(d2>maxDelta*maxDelta){
                        auto shift=mul(d,.5f*(1-maxDelta/std::sqrt(d2)));
                        a=sub(a,shift);b=add(b,shift);
                    }
                }
            }
        }
        // Smooth the grid before solving real triangles. Follow approaching
        // contacts faster than release. Never post-filter solved vertices.
        if(continuous){
            lastField.resize(grid.size());
            for(size_t i=0;i<grid.size();++i){
                auto p=grid[i];
                P now={dot(p,x)/scale,dot(p,down)/scale,dot(p,z)/scale};
                auto& prev=lastField[i];
                prev=followContact(prev,now,response,carry);
                grid[i]=mul(add(add(mul(x,prev[0]),mul(down,prev[1])),mul(z,prev[2])),scale);
            }
        }
        const bool warm=carry&&lastResidual.size()==cloth.size();
        if(panel)lastResidual.resize(cloth.size());
        for(size_t i=0;i<cloth.size();i++){
            auto base=drape.ribbons.empty()||i<drape.boundary?field(i):P{};
            offset[i]=base;
            if(warm){
                auto t=lastResidual[i];
                auto v=mul(add(add(mul(x,t[0]),mul(down,t[1])),mul(z,t[2])),scale);
                offset[i]=add(offset[i],mul(v,1-response));
            }
            // A single grid cell can span almost a whole short skirt.
            // Prefer the current skinned shape to the coarse prediction.
            // Every triangle still receives the full local contact solve.
            if(shortWrap){
                offset[i]=mul(offset[i],.25f);
                base=mul(base,.25f);
            }
            // Save the unmodified sample for subtraction after projection.
            if(panel)lastResidual[i]=base;
        }
        // All relaxation passes use the same posed triangle geometry.
        altitudes.resize(faces.size()*3);
        size_t corner=0;
        for(auto f:faces)for(int k=0;k<3;k++){
            auto i=f[k],j=f[(k+1)%3],l=f[(k+2)%3];
            P a=sub(posed[i],posed[j]),b=sub(posed[l],posed[j]);
            float t=std::clamp(dot(a,b)/std::max(dot(b,b),1.e-12f),0.f,1.f);
            P h=sub(a,mul(b,t));
            altitudes[corner++]={t,dot(h,h),1/(1+t*t+(1-t)*(1-t))};
        }
        if constexpr(Cache)lastWrite.assign(offset.size(),0);
        unsigned serial=0,separation=0,strain=0,orientation=0;
        auto visit=[&](unsigned& last){
            if constexpr(!Cache)return Visit{};
            if(proxy.local)return Visit{};
            auto previous=last;
            last=++serial;
            return Visit{lastWrite.data(),previous,last};
        };
        // Only local constraints can reuse clean faces. Grid sweeps
        // and phase changes require a complete pass in mesh order.
        if(Cache&&continuous)proxy.reset();
        for(int pass=0;pass<(continuous?20:16);pass++){
            if(!separate(true,shortWrap?.003f:.008f,visit(separation),bounds))break;
            constrain(.48f,visit(strain));
        }
        for(int pass=0;pass<6;pass++)if(!constrain(.48f,visit(strain)))break;
        skirtLayers.bend.limitSpan(*this);
        drape.supportBand(*this);
        // A different margin or strain limit requires a full first sweep.
        separation=strain=0;
        if(Cache&&continuous)proxy.reset();
        for(int pass=0;pass<12;pass++){
            bool contact=separate(true,continuous?.002f:.001f,visit(separation),bounds);
            if(contact)constrain(.78f,visit(strain));
            if(!orient(nullptr,visit(orientation))&&!contact)break;
        }
        proxy.local=false;
        if(panel){
            // Keep only the local projection left over from the filtered
            // grid. Never feed a lining repair or bind-space clamp back
            // into the next pose. Every contact is solved again.
            for(size_t i=0;i<offset.size();++i){
                auto v=sub(offset[i],lastResidual[i]);
                lastResidual[i]={dot(v,x)/scale,dot(v,down)/scale,dot(v,z)/scale};
            }
        }
        // Limit in bind space before final fold repair. An independent clamp
        // after orientation can invert neighbouring triangles at bent knees.
        if(pmxHipWidth){
            for(size_t i=0;i<cloth.size();++i){
                auto& m=blend[i];
                auto local=inverseVector(m,offset[i]);
                float length=std::sqrt(dot(local,local));
                if(!(length>1.e-7f))continue;
                float limit=limitCorrection(length,i);
                if(length>limit){offset[i]=mul(offset[i],limit/length);++limited;}
            }
            for(int pass=0;pass<3;pass++)if(!constrain(.78f))break;
        }
        for(int pass=0;pass<(continuous?12:6);pass++){
            preserveLayers();
            if(!orient())break;
        }
        preserveLayers();
        finishLayers(repairLayers());
        drape.solve(*this);
    }
    bool repairLayers(){
        bool repaired=repairLining();
        return skirtLayers.repair(*this)||repaired;
    }

    // Limiting strain before preserving layer order still leaves a short
    // edge vulnerable when the last lining and winding corrections move
    // only one endpoint. Propagate the displacement to the less displaced
    // side, so the other vertex stays outside the body envelope.
    bool limitStretchedEdges(bool relaxed=true){
        const float maxRatio=relaxed?2.5f:2.35f;
        const float recoveryRatio=relaxed?2.15f:2.05f; // Leave room for the next winding correction.
        bool moved=false;
        float minEdge2=.000025f*scale*scale;
        for(const auto& f:faces){
            for(int k=0;k<3;++k){
                auto a=f[k],b=f[(k+1)%3];
                auto u=sub(posed[a],posed[b]);
                auto v=add(u,sub(offset[a],offset[b]));
                auto rest2=std::max(dot(u,u),minEdge2),length2=dot(v,v);
                if(length2<=maxRatio*maxRatio*rest2)continue;
                auto correction=mul(v,1-recoveryRatio*std::sqrt(rest2/length2));
                if(dot(offset[a],offset[a])>dot(offset[b],offset[b]))
                    offset[b]=add(offset[b],correction);
                else
                    offset[a]=sub(offset[a],correction);
                moved=true;
            }
        }
        return moved;
    }
    float correctionRadius(size_t i)const{
        // Let the panel swing around the waist, with a bounded lever.
        auto arm=sub(cloth[i].rest,center);
        float lateral=.5f*std::sqrt(arm[0]*arm[0]+arm[2]*arm[2]);
        return std::min(.38f,std::max({.26f,.25f+std::abs(arm[1]),.25f+lateral}));
    }
    // Project the inverse-skin budget while the offsets are still in world
    // space. A final per-vertex clip alone can invert the lining or fold a
    // strip next to a knee. Only reopen the solver on a constraint violation.
    void foldAfterLimit(bool pending=false){
        auto& bend=skirtLayers.bend;
        if(bend.hinges.empty())return;
        auto clampRadius=[&](bool record){
            bool changed=false;
            for(size_t i=0;i<cloth.size();++i){
                auto& d=offset[i];
                if(dot(d,d)<1.e-12f)continue;
                auto local=inverseVector(blend[i],d);
                float d2=dot(local,local);
                if(!(d2>.26f*.26f))continue;
                float radius=correctionRadius(i);
                if(d2<=radius*radius*1.000002f)continue;
                if(record)++limited;
                d=mul(d,radius/std::sqrt(d2));changed=true;
            }
            return changed;
        };
        // Move both surfaces. Pushing the cover alone fails if the cover
        // is the side already at its radius limit.
        auto fixLayers=[&](){
            bool moved=false;
            for(auto [inner,outer,normal]:layers){
                auto& m=blend[outer];
                auto axis=unit(sub(point(m,normal),col(m,12)));
                auto a=add(posed[inner],offset[inner]),b=add(posed[outer],offset[outer]);
                float gap=dot(sub(b,a),axis);
                if(!(gap<0))continue;
                auto change=mul(axis,.55f*(.00008f*scale-gap));
                offset[outer]=add(offset[outer],change);
                offset[inner]=sub(offset[inner],change);
                moved=true;
            }
            return moved;
        };
        // Only share contact displacement across an abrupt residual on a
        // previously flat strip. Keep the common translation, and let the
        // ordinary angular projection recover the authored fold.
        auto relaxKinks=[&](bool checkFold=false){
            bool changed=false;
            auto at=[&](auto i){return add(posed[i],offset[i]);};
            for(const auto& e:bend.hinges){
                auto a=e.a,b=e.b,p=e.p,q=e.q;
                const P edge=sub(at(b),at(a));
                auto n=cross(edge,sub(at(p),at(a))),m=cross(sub(at(q),at(a)),edge);
                const float nn=dot(n,n),mm=dot(m,m);
                if(!(nn>1.e-18f&&mm>1.e-18f)||dot(n,m)>=(checkFold?0.f:e.rescue*std::sqrt(nn*mm)))continue;
                auto base=sub(posed[b],posed[a]);
                auto u=cross(base,sub(posed[p],posed[a])),v=cross(sub(posed[q],posed[a]),base);
                if(dot(u,v)<.55f*std::sqrt(dot(u,u)*dot(v,v)))continue;
                if(checkFold)return true;
                if(bend.shareSides(*this,e)){changed=true;continue;}
                auto mean=mul(add(add(offset[p],offset[q]),add(offset[a],offset[b])),.25f);
                for(auto i:{a,b,p,q})offset[i]=add(offset[i],mul(sub(mean,offset[i]),.42f));
                changed=true;
            }
            return changed;
        };
        bool clamped=clampRadius(true),reopen=false;
        const std::array<size_t,3>* recovering=nullptr;
        for(int pass=0;pass<16;++pass){
            bool changed=fixLayers();
            if(pass==0&&!clamped&&!changed&&!pending)return;
            if(pass<8&&relaxKinks())changed=true;
            if(pass==0&&!clamped&&!changed)return;
            if((pass<9||reopen)&&bend.restore(*this,true))changed=true;
            if(limitStretchedEdges())changed=true;
            // If only one clipped fold remains, propagate from its three
            // corners. Any further constraint write needs a full sweep.
            bool local=recovering&&!clamped&&!changed&&bend.touched.size()==cloth.size();
            if(local){
                std::fill(bend.touched.begin(),bend.touched.end(),0u);
                for(auto i:*recovering)bend.touched[i]=1;
            }
            bool winding=false;
            for(int it=0;it<12;++it){
                if(!(winding=local?bend.winding(*this,1):orient()))break;
            }
            clamped=clampRadius(false);
            if(clamped||changed)continue;
            // Strain can rotate a short hinge after the last bend pass.
            // Reopen only on opposing normals in a previously flat strip.
            if(pass>=9&&!reopen&&relaxKinks(true)){reopen=true;continue;}
            // A clipped sliver can need several sweeps to regain winding.
            // Only retry inversions, then keep the skinning margin on
            // the recovering face rather than stopping at round-off.
            if(!winding)break;
            for(const auto& f:faces){
                auto [a,b,c]=f;
                auto u=sub(posed[b],posed[a]),v=sub(posed[c],posed[a]);
                auto x=add(u,sub(offset[b],offset[a])),y=add(v,sub(offset[c],offset[a]));
                auto n=cross(u,v);
                float area=dot(cross(x,y),n);
                if(area>=0){
                    if(recovering!=&f)continue;
                    float span2=std::max(dot(x,x),dot(y,y));
                    if(area>=windingMargin()*std::sqrt(dot(n,n)*span2))continue;
                }
                recovering=&f;changed=true;break;
            }
            if(!changed)break;
        }
    }
    void finishLayers(bool repaired){
        if(repaired){
            for(int pass=0;pass<(continuous?14:6);pass++)if(!orient())break;
        }

        // Give the contact and bend projections room to converge together.
        // The original safety pass remains the last word on edge length.
        auto& bend=skirtLayers.bend;
        constexpr int bendSweeps=7;
        bool pending=false;
        for(int pass=0;pass<(bend.hinges.empty()?10:20);++pass){
            bool stretched=limitStretchedEdges(bend.hinges.empty()||pass>=4);
            // Give ordinary contact time to converge before projecting
            // the residual bend along a nearly pinned supporting surface.
            if(pass<bendSweeps&&bend.restore(*this,!stretched,pass>=3)){
                // A last contact sweep may reintroduce a kink even when no
                // vertex hits the inverse-skin limit. Check only on exhaustion.
                if(pass+1==bendSweeps)pending=true;
                bend.contacts(*this,.00015f);
                repairLining();
                if(!skirtLayers.pairs.empty())skirtLayers.order(*this);
            }else if(!stretched)break;
            for(int it=0;it<(bend.hinges.empty()?3:18);++it)if(!orient())break;
        }
        foldAfterLimit(pending);
        for(size_t i=0;i<cloth.size();i++){
            auto& d=offset[i];
            if(dot(d,d)<1.e-12f){d={};continue;}
            d=inverseVector(blend[i],d);
            float length=std::sqrt(dot(d,d));
            if(!std::isfinite(length)||length<1.e-7f){d={};++limited;continue;}
            float limit=pmxHipWidth?limitCorrection(100.f,i):limitCorrection(length,i);
            if(!bend.hinges.empty()&&length>limit)limit=correctionRadius(i);
            if(length>limit){d=mul(d,limit/length);++limited;}
            peak=std::max(peak,std::min(length,limit));++contacts;
        }
    }
    float windingMargin()const{return .000015f*scale;}
    // Project signed area on the uncorrected posed normal. Use a fraction
    // of its area so narrow pleats keep their original winding.
    bool orient(const std::vector<float>* mobility=nullptr,Visit visit={}){
        bool changed=false;
        for(const auto& f:faces){
            if(visit.skip(f))continue;
            auto [a,b,c]=f;
            auto u=sub(posed[b],posed[a]),v=sub(posed[c],posed[a]);
            auto n=cross(u,v);float area2=dot(n,n);
            if(area2<1.e-18f)continue;
            u=add(u,sub(offset[b],offset[a]));
            v=add(v,sub(offset[c],offset[a]));
            float error=.12f*area2-dot(cross(u,v),n);
            // A nearly coincident edge may still have positive area before
            // skinning. Test the absolute margin when it has contracted,
            // leaving the uncompressed rest pose alone.
            if(skirtLayers.bend.hinges.empty()){
                if(error<=0)continue;
            }else{
                // A seam can be thinner than the precision of its world
                // coordinates even before contact. A displaced seam needs
                // the same absolute margin as a contracted one. Never move
                // untouched vertices solely to inflate their rest altitude.
                const float margin=windingMargin();
                const float span2=std::max(dot(u,u),dot(v,v));
                if(error<=-.65f*area2&&(area2>=margin*margin*span2||
                   (offset[a]==P{}&&offset[b]==P{}&&offset[c]==P{})))continue;
                error+=std::max(0.f,margin*std::sqrt(area2*span2)-.12f*area2);
            }
            if(error<=0)continue;
            auto gb=cross(v,n),gc=cross(n,u),ga=mul(add(gb,gc),-1);
            float wa=mobility?(*mobility)[a]:1.f,wb=mobility?(*mobility)[b]:1.f,wc=mobility?(*mobility)[c]:1.f;
            float denom=dot(ga,ga)*wa+dot(gb,gb)*wb+dot(gc,gc)*wc;
            if(denom<1.e-24f)continue;
            float step=error/denom;
            offset[a]=add(offset[a],mul(ga,step*wa));
            offset[b]=add(offset[b],mul(gb,step*wb));
            offset[c]=add(offset[c],mul(gc,step*wc));
            if(proxy.local)proxy.touch({a,b,c});
            visit.touch(f);
            changed=true;
        }
        return changed;
    }
    // Limit changes across each triangle altitude, including long skinny
    // triangles where edge lengths alone cannot detect a folding pleat.
    bool constrain(float strength,Visit visit={}){
        bool changed=false;
        for(size_t n=0;(n=proxy.next<false>(n,faces.size()))<faces.size();++n){
            auto f=faces[n];
            if(visit.skip(f))continue;
            for(int k=0;k<3;k++){
                auto i=f[k],j=f[(k+1)%3],l=f[(k+2)%3];
                auto [t,height2,w]=altitudes[n*3+k];
                P d=sub(offset[i],add(mul(offset[j],1-t),mul(offset[l],t)));
                float d2=dot(d,d),limit=strength*height2;
                if(d2<=limit)continue;
                changed=true;
                auto shift=mul(d,(1-std::sqrt(limit/d2)));
                offset[i]=sub(offset[i],mul(shift,w));
                offset[j]=add(offset[j],mul(shift,w*(1-t)));
                offset[l]=add(offset[l],mul(shift,w*t));
                visit.touch(f);
                proxy.touch(f);
            }
        }
        return changed;
    }
    bool separate(bool local=false,float margin=.008f,Visit visit={},const Support* bounds=nullptr){
        bool changed=false;
#if defined(_M_X64) || defined(__SSE2__)
        const ExternalSkirtSupport<N> planes(normals);
#endif
        ExternalSkirtEnvelope<B,N> envelope;
        if(continuous)envelope.prepare(hull);
        if(!local)beginFieldSweep();
        size_t index=0;
        if(proxy.local)proxy.possible+=faces.size();
        while((index=proxy.next<true>(index,faces.size()))<faces.size()){
            auto ids=faces[index];
            int candidate=outward[index++];
            if(proxy.local)++proxy.visits;
            if(visit.skip(ids))continue;
            P p[3];
            float lo=B,hi=-1;
            for(int j=0;j<3;j++){
                float t;
                if(local){
                    p[j]=add(posed[ids[j]],offset[ids[j]]);
                    t=level(p[j]);
                }else t=sampleField(ids[j],p[j]);
                lo=std::min(lo,t);hi=std::max(hi,t);
            }
            if(hi<0||lo>=B||!std::isfinite(lo+hi))continue;
            // Interpolate support at triangle ends, keeping all intervening rings.
            lo=std::max(0.f,lo);hi=std::min(float(B-1),hi);
            auto normal=normals[candidate];
            float clearance=std::min({dot(p[0],normal),dot(p[1],normal),dot(p[2],normal)})-(local?margin:.004f)*scale;
            int first=int(lo),end=int(hi);
            if(continuous&&envelope.clear(first,end,candidate,clearance))continue;
            int last=end+(hi>float(end));
            auto support=[&](int k){
                auto row=[&](float t){
                    int u=int(t),v=std::min(u+1,B-1);
                    float a=hull[u].support[k],b=hull[v].support[k];
                    if(!hull[u].valid||!hull[v].valid)return std::max(a,b);
                    float y=a+(t-u)*(b-a);
                    return local?y+.20f*(std::max(a,b)-y):y;
                };
                float h=std::max(row(lo),row(hi));
                for(int j=int(lo)+1;j<hi;++j)h=std::max(h,hull[j].support[k]);
                return h;
            };
            bool clear=true;
            const auto* range=bounds?bounds+rangeIndex(first,last):nullptr;
            if(continuous)clear=support(candidate)<=clearance;
            else if(range)clear=!((*range)[candidate]>clearance);
            else for(int j=first;j<=last;j++)if(hull[j].support[candidate]>clearance){clear=false;break;}
            if(clear)continue;
            auto group=(!bounds||proxy.node.empty())?SkirtChains::none:proxy.node[index-1];
            if(group!=SkirtChains::none&&continuous){
                int k=proxy.axis[group];
                if(k>=0&&k!=candidate){
                    auto n=normals[k];
                    float bound=support(k)+(local?margin:.004f)*scale;
                    if(bound-std::min({dot(p[0],n),dot(p[1],n),dot(p[2],n)})<=0){
                        ++proxy.rejected;
                        continue;
                    }
                }
            }
            auto r=radial[index-1];
            float best=1.e6f,plane=0;int axis=-1;
            P gradient{};float sum=0;
#if defined(_M_X64) || defined(__SSE2__)
            if(continuous){
                auto hit=local?planes.scan<true>(hull,lo,hi,p,r,directions(),margin,scale)
                              :planes.scan<false>(hull,lo,hi,p,r,directions(),.004f,scale);
                if(hit.clear>=0&&group!=SkirtChains::none)proxy.axis[group]=hit.clear;
                axis=hit.axis;plane=hit.plane;gradient=hit.gradient;sum=hit.sum;
            }else
#endif
            for(int k=0;k<N;k++){
                float bound=-1.e6f;
                if(continuous)bound=support(k);
                else if(range)bound=(*range)[k];
                else for(int j=first;j<=last;j++)bound=std::max(bound,hull[j].support[k]);
                bound+=(local?margin:.004f)*scale;
                float gap=bound-std::min({dot(p[0],normals[k]),dot(p[1],normals[k]),dot(p[2],normals[k])});
                if(gap<=0){
                    if(group!=SkirtChains::none)proxy.axis[group]=k;
                    axis=-1;break;
                }
                float align=dot(r,directions()[k]);
                if(align<.1f)continue;
                float cost=gap/(.4f+.6f*align);
                if(cost<best){best=cost;axis=k;plane=bound;}
                // A tiny pose change can exchange the winning plane. Blend
                // directions on the grid only, not the final projection.
                if(continuous&&!local){
                    float w=align/(.005f*scale+cost);w*=w;w*=w;
                    gradient=add(gradient,mul(normals[k],w));sum+=w;
                }
            }
            if(axis<0)continue;
            float gap=0;size_t worst=0;
            for(int j=0;j<3;j++){
                float depth=plane-dot(p[j],normals[axis]);
                if(depth>gap){gap=depth;worst=ids[j];}
            }
            if(!local||gap>.00005f*scale)changed=true;
            if(local){
                for(int j=0;j<3;j++)offset[ids[j]]=add(offset[ids[j]],mul(normals[axis],std::max(0.f,plane-dot(p[j],normals[axis]))));
                visit.touch(ids);
                proxy.touch(ids);
            }else if(gap>0){
                auto move=continuous&&sum>0?mul(gradient,gap/sum):mul(normals[axis],gap);
                // Use the slope of the leg to lift the cloth at a rising
                // knee instead of treating the thigh as a vertical wall.
                if(continuous&&first>0&&last+1<B&&hull[first-1].valid&&hull[last+1].valid){
                    float slope=(hull[last+1].support[axis]-hull[first-1].support[axis])/
                                (.02f*scale*(last-first+2));
                    float slide=std::clamp(slope,-.8f,.8f);
                    move=mul(sub(move,mul(down,slide*gap)),1.f/(1+slide*slide));
                }
                push(worst,move);
            }
        }
        return changed;
    }
};
}
