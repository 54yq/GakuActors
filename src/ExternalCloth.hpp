#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>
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
        void updateFrames(const P* vertices,P* normals,T* tangents,bool restore){
            for(auto& c:corners)c.now={};
            if(!restore)for(auto& f:patches){
                auto [a,b,c]=f.corner;
                auto origin=vertices[corners[a].vertex];
                auto g=cross(sub(vertices[corners[b].vertex],origin),sub(vertices[corners[c].vertex],origin));
                for(auto j:f.corner)corners[j].now=add(corners[j].now,g);
            }
            for(auto& c:corners){
                auto norm=[](P v){return mul(v,1/std::sqrt(std::max(1.e-19f,dot(v,v))));};
                auto a=norm(c.rest),b=norm(c.now),axis=cross(a,b);
                float cosine=std::clamp(dot(a,b),-1.f,1.f);
                auto rotate=[&](P v){
                    if(restore||cosine>.999999f||dot(a,a)<.99f||dot(b,b)<.99f)return v;
                    if(cosine<-.9999f)return mul(v,-1);
                    return unit(add(add(mul(v,cosine),cross(axis,v)),mul(axis,dot(axis,v)/(1+cosine))));
                };
                normals[c.vertex]=rotate(c.normal);
                if(tangents){
                    auto t=rotate(c.tangent);
                    for(int i=0;i<3;++i)tangents[c.vertex][i]=t[i];
                }
            }
        }
    };
    std::vector<Panel> parts;
    std::vector<Node> legs,cloth;
    std::vector<std::array<size_t,3>> faces;
    std::vector<std::array<size_t,3>> caps;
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
            if(gap<=0)continue;
            float excess=dot(sub(offset[inner],offset[outer]),n)-.1f*gap;
            if(excess>0)offset[outer]=add(offset[outer],mul(n,excess));
        }
    }
    void prepare(const ExternalRig& rig,const RigPlan& plan){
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
        std::map<P,size_t> sewn;
        std::map<P,size_t> samples;
        std::set<std::pair<size_t,size_t>> segments;
        for(size_t i=0;i<parts.size();i++){
            auto& src=rig.parts[i];auto& dst=parts[i];
            dst.count=src.vertices.size();
            std::vector<size_t> ids(dst.count,SIZE_MAX);
            std::vector<size_t> legIds(dst.count,SIZE_MAX);
            for(size_t j=0;j<dst.count;j++){
                auto v=src.vertices[j];auto w=src.skin.at(j);
                float h=center[1]-v[1];
                if(h<-.09f||h>.65f)continue;
                float thigh=0,skirt=0;
                for(int k=0;k<4;k++)if(w.weight[k]>0){
                    auto& name=plan.targets.at(w.index[k]);
                    if(name.ends_with("UpLeg")||name=="LeftLeg"||name=="RightLeg")thigh+=w.weight[k];
                    if(name.find("Skirt")!=std::string::npos)skirt+=w.weight[k];
                }
                if(plan.panels.count(v)||(skirt>.05f&&thigh<=.55f)){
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
        if(legs.empty()||cloth.empty())return;
        pairLayers(rig);
        // A closed underskirt often has a horizontal triangle fan through
        // the body. Its centre cannot be projected onto the outside wall.
        std::vector<unsigned> degree(cloth.size());
        for(auto f:faces)for(auto i:f)++degree[i];
        std::erase_if(faces,[&](auto f){
            for(auto i:f){
                auto v=sub(cloth[i].rest,center);
                if(degree[i]>=10&&std::hypot(v[0],v[2])<.055f){
                    caps.push_back(f);return true;
                }
            }
            return false;
        });

        // A pleat usually stays near its rest sector. Try this separating
        // plane first, falling back to the full search for contacts.
        for(auto ids:faces){
            P r{};
            for(auto i:ids)r=add(r,sub(cloth[i].rest,center));
            outward.push_back((N+int(std::round(std::atan2(r[2],r[0])*N/6.2831853f)))%N);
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
        auto& s=stencil[i];P d{};
        for(int k=0;k<8;k++)d=add(d,mul(grid[s.base+jump[k]],s.weights[k]));
        return d;
    }
    void push(size_t i,P delta){
        auto& s=stencil[i];float sum=0;
        for(auto w:s.weights)sum+=w*w;
        for(int k=0;k<8;k++){
            auto& d=grid[s.base+jump[k]];
            d=add(d,mul(delta,s.weights[k]/sum));
        }
    }
    void solve(){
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
        auto sample=[&](P v){
            float t=level(v);if(!(t>=0&&t<B))return;
            int j=int(t);
            for(int i=j;i<=std::min(B-1,j+1);i++){
                auto& s=hull[i];s.valid=true;
                for(int k=0;k<N;k++)s.support[k]=std::max(s.support[k],dot(v,normals[k]));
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
                auto& slice=hull[int(j)];slice.valid=true;
                for(int k=0;k<N;k++)slice.support[k]=std::max(slice.support[k],dot(p,normals[k]));
            }
        }
        for(size_t i=0;i<cloth.size();i++){
            blend[i]=matrix(cloth[i].w);
            posed[i]=sub(point(blend[i],cloth[i].rest),origin);
        }
        seed(x,z);
        for(int pass=0;pass<5;pass++){
            if(!separate()&&pass==0){std::fill(offset.begin(),offset.end(),P{});return;}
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
        for(size_t i=0;i<cloth.size();i++){
            offset[i]=field(i);
        }
        for(int pass=0;pass<16;pass++){
            if(!separate(true))break;
            constrain(.48f);
        }
        for(int pass=0;pass<6;pass++)if(!constrain(.48f))break;
        for(int pass=0;pass<12;pass++){
            bool contact=separate(true,.001f);
            if(contact)constrain(.78f);
            if(!orient()&&!contact)break;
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
        for(int pass=0;pass<6;pass++){
            preserveLayers();
            if(!orient())break;
        }
        preserveLayers();

        for(size_t i=0;i<cloth.size();i++){
            auto& d=offset[i];
            if(dot(d,d)<1.e-12f){d={};continue;}
            d=inverseVector(blend[i],d);
            float length=std::sqrt(dot(d,d));
            if(!std::isfinite(length)||length<1.e-7f){d={};++limited;continue;}
            float limit=pmxHipWidth?limitCorrection(100.f,i):limitCorrection(length,i);
            if(length>limit){d=mul(d,limit/length);++limited;}
            peak=std::max(peak,std::min(length,limit));++contacts;
        }
    }
    // Project signed area on the uncorrected posed normal. Use a fraction
    // of its area so narrow pleats keep their original winding.
    bool orient(const std::vector<float>* mobility=nullptr){
        bool changed=false;
        for(auto [a,b,c]:faces){
            auto u=sub(posed[b],posed[a]),v=sub(posed[c],posed[a]);
            auto n=cross(u,v);float area2=dot(n,n);
            if(area2<1.e-18f)continue;
            u=add(u,sub(offset[b],offset[a]));
            v=add(v,sub(offset[c],offset[a]));
            float error=.12f*area2-dot(cross(u,v),n);
            if(error<=0)continue;
            auto gb=cross(v,n),gc=cross(n,u),ga=mul(add(gb,gc),-1);
            float wa=mobility?(*mobility)[a]:1.f,wb=mobility?(*mobility)[b]:1.f,wc=mobility?(*mobility)[c]:1.f;
            float denom=dot(ga,ga)*wa+dot(gb,gb)*wb+dot(gc,gc)*wc;
            if(denom<1.e-24f)continue;
            float step=error/denom;
            offset[a]=add(offset[a],mul(ga,step*wa));
            offset[b]=add(offset[b],mul(gb,step*wb));
            offset[c]=add(offset[c],mul(gc,step*wc));
            changed=true;
        }
        return changed;
    }
    // Limit changes across each triangle altitude, including long skinny
    // triangles where edge lengths alone cannot detect a folding pleat.
    bool constrain(float strength){
        bool changed=false;
        for(auto f:faces)for(int k=0;k<3;k++){
            auto i=f[k],j=f[(k+1)%3],l=f[(k+2)%3];
            P a=sub(posed[i],posed[j]),b=sub(posed[l],posed[j]);
            float t=std::clamp(dot(a,b)/std::max(dot(b,b),1.e-12f),0.f,1.f);
            P h=sub(a,mul(b,t)),d=sub(offset[i],add(mul(offset[j],1-t),mul(offset[l],t)));
            float d2=dot(d,d),limit=strength*dot(h,h);
            if(d2<=limit)continue;
            changed=true;
            auto shift=mul(d,(1-std::sqrt(limit/d2)));
            float w=1/(1+t*t+(1-t)*(1-t));
            offset[i]=sub(offset[i],mul(shift,w));
            offset[j]=add(offset[j],mul(shift,w*(1-t)));
            offset[l]=add(offset[l],mul(shift,w*t));
        }
        return changed;
    }
    bool separate(bool local=false,float margin=.008f){
        bool changed=false;
        size_t index=0;
        for(auto ids:faces){
            int candidate=outward[index++];
            P p[3],r{};
            float lo=B,hi=-1;
            for(int j=0;j<3;j++){
                p[j]=add(posed[ids[j]],local?offset[ids[j]]:field(ids[j]));
                r=add(r,sub(cloth[ids[j]].rest,center));
                float t=level(p[j]);lo=std::min(lo,t);hi=std::max(hi,t);
            }
            if(hi<0||lo>=B||!std::isfinite(lo+hi))continue;
            int first=int(std::max(0.f,lo)),last=int(std::min(float(B-1),std::ceil(hi)));
            auto normal=normals[candidate];
            float clearance=std::min({dot(p[0],normal),dot(p[1],normal),dot(p[2],normal)})-(local?margin:.004f)*scale;
            bool clear=true;
            for(int j=first;j<=last;j++)if(hull[j].support[candidate]>clearance){clear=false;break;}
            if(clear)continue;
            r[1]=0;r=unit(r);
            float best=1.e6f,plane=0;int axis=-1;
            for(int k=0;k<N;k++){
                float bound=-1.e6f;
                for(int j=first;j<=last;j++)bound=std::max(bound,hull[j].support[k]);
                bound+=(local?margin:.004f)*scale;
                float gap=bound-std::min({dot(p[0],normals[k]),dot(p[1],normals[k]),dot(p[2],normals[k])});
                if(gap<=0){axis=-1;break;}
                float align=dot(r,directions()[k]);
                if(align<.1f)continue;
                float cost=gap/(.4f+.6f*align);
                if(cost<best){best=cost;axis=k;plane=bound;}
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
            }else if(gap>0)push(worst,mul(normals[axis],gap));
        }
        return changed;
    }
};
}
