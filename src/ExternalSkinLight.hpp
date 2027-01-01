#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors::SkinLight {
inline float smooth(float x){
    x=std::clamp(x,0.f,1.f);
    return x*x*(3-2*x);
}
inline float dot(const RigPoint& a,const RigPoint& b){
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}
inline bool blend(RigPoint& n,const RigPoint& toward,float t){
    if(!(t>0&&dot(n,toward)>.1f))return false;
    RigPoint q;
    for(int j=0;j<3;j++)q[j]=std::lerp(n[j],toward[j],t);
    float len=std::sqrt(dot(q,q));
    if(!(len>.1f&&std::isfinite(len)))return false;
    for(int j=0;j<3;j++)n[j]=q[j]/len;
    return true;
}

// A material split duplicates the corners and can have unrelated UV layouts.
// Match edges in bind space, keeping the final face normal on both sides.
struct JawSeam {
    using Corners=std::map<int,RigPoint>;
    std::map<const ExternalPart*,Corners> rims;
    const Corners* find(const ExternalPart& p)const{
        auto it=rims.find(&p);
        return it==rims.end()?nullptr:&it->second;
    }
    static int binding(const RigWeight& w,const RigPlan& plan){
        for(int j=0;j<4;++j)if(w.weight[j]>.5f&&size_t(w.index[j])<plan.targets.size()){
            auto& bone=plan.targets[w.index[j]];
            if(bone=="Head"||bone=="Neck")return w.index[j];
        }
        return -1;
    }
    void match(const ExternalPart& face,const ExternalPart& body,const RigPlan& plan,
               const std::vector<RigPoint>& normals,float lip){
        if(face.skin.size()!=face.vertices.size()||face.normals.size()!=face.vertices.size()||
           normals.size()!=face.vertices.size()||body.skin.size()!=body.vertices.size()||
           body.normals.size()!=body.vertices.size()||!(lip>1&&lip<1.9f))return;
        using Edge=std::pair<RigPoint,RigPoint>;
        std::map<RigPoint,int> points;
        std::set<Edge> edges;
        std::map<RigPoint,float> extensions;
        const bool skin=body.neckSurface||body.pmxSurface==ExternalPart::PmxSurface::Skin;
        // Some faces include the upper neck, with nearly horizontal
        // normals around the side of the throat. Require a matching
        // neck contribution on the two meshes before following that ring.
        auto neckWeight=[&](const RigWeight& w){
            float neck=0,head=0;
            for(int j=0;j<4;j++)if(w.weight[j]>0&&size_t(w.index[j])<plan.targets.size()){
                auto& key=plan.targets[w.index[j]];
                if(key=="Neck")neck+=w.weight[j];
                if(key=="Head")head+=w.weight[j];
            }
            return head+neck>.99f?neck:-1.f;
        };
        for(size_t i=0;i<normals.size();++i){
            auto v=face.vertices[i];
            // An integrated upper neck can face forward. Only accept that
            // case on the neck bone, well behind the lips.
            if(!(v[2]<.05f&&v[1]>lip-.075f&&v[1]<lip+.02f))continue;
            int bone=binding(face.skin[i],plan);
            if(bone<0)continue;
            bool underside=face.normals[i][1]<=-.55f;
            bool throat=plan.targets[bone]=="Neck"&&v[1]<=lip-.01f;
            if(v[2]<0&&(v[2]<=-.077f||std::abs(v[0])>=.051f))continue;
            bool front=v[2]>=0&&(underside||throat);
            bool back=v[2]<0&&body.neckSurface&&plan.targets[bone]=="Head"&&underside;
            if(!front&&!back){
                float neck=neckWeight(face.skin[i]);
                bool side=skin&&face.normals[i][1]<=-.45f&&neck>=0&&v[2]<.025f&&std::abs(v[0])<.051f;
                bool ring=v[2]<0&&(skin||throat)&&neck>=.1f;
                if(!side&&!ring)continue;
                extensions.emplace(v,neck);
            }
            points.emplace(v,int(i));
        }
        if(points.size()<2)return;
        auto eachEdge=[](const ExternalPart& part,auto visit){
            for(size_t i=0;i+2<part.triangles.size();i+=3)
                for(int k=0;k<3;k++)visit(part.triangles[i+k],part.triangles[i+(k+1)%3]);
        };
        eachEdge(face,[&](int a,int b){
            auto x=face.vertices.at(a),y=face.vertices.at(b);
            if(x!=y&&points.contains(x)&&points.contains(y))edges.insert(std::minmax(x,y));
        });
        if(edges.empty())return;
        constexpr float tol=.0001f;
        std::vector<int> paired(body.vertices.size(),-1);
        for(size_t i=0;i<body.vertices.size();++i){
            auto v=body.vertices[i];
            int bone=binding(body.skin[i],plan);
            if(bone<0||v[1]<lip-.076f||v[1]>lip+.021f)continue;
            float best=tol*tol;
            for(auto it=points.lower_bound({v[0]-tol,-2,-2});it!=points.end()&&it->first[0]<=v[0]+tol;++it){
                if(binding(face.skin[it->second],plan)!=bone)continue;
                if(auto ext=extensions.find(it->first);ext!=extensions.end()){
                    float agreement=ext->second<.1f?.98f:.8f;
                    if(dot(face.normals[it->second],body.normals[i])<agreement||
                       std::abs(ext->second-neckWeight(body.skin[i]))>.01f)continue;
                }
                float d=0;
                for(int k=0;k<3;k++){float x=v[k]-it->first[k];d+=x*x;}
                if(d<best){paired[i]=it->second;best=d;}
            }
        }
        std::set<RigPoint> shared;
        std::map<RigPoint,std::vector<RigPoint>> continuation;
        eachEdge(body,[&](int a,int b){
            int x=paired.at(a),y=paired.at(b);
            if(x<0||y<0)return;
            auto edge=std::minmax(face.vertices[x],face.vertices[y]);
            if(!edges.contains(edge))return;
            if(edge.first[2]>=0&&edge.second[2]>=0&&
               !extensions.contains(edge.first)&&!extensions.contains(edge.second)){
                shared.insert(edge.first);shared.insert(edge.second);
            }else{
                continuation[edge.first].push_back(edge.second);
                continuation[edge.second].push_back(edge.first);
            }
        });
        if(shared.empty())return;
        // Require a continuous chain of actual edges on both meshes.
        std::vector<RigPoint> pending(shared.begin(),shared.end());
        while(!pending.empty()){
            auto it=continuation.find(pending.back());pending.pop_back();
            if(it==continuation.end())continue;
            for(auto v:it->second)if(shared.insert(v).second)pending.push_back(v);
        }
        // UV splits can give the two ends of a shared fan different
        // normals. Sampling the first corner makes the two sides of the
        // neck depend on triangle order. Resolve only smooth posterior
        // splits, or a symmetric export seam exactly on the midline.
        std::map<RigPoint,std::set<RigPoint>> fans;
        auto& faceRim=rims[&face];
        for(size_t i=0;i<normals.size();++i){
            auto v=face.vertices[i];
            if(!shared.contains(v))continue;
            faceRim[int(i)]=normals[i];
            if(v[2]<0&&binding(face.skin[i],plan)==binding(face.skin[points.at(v)],plan))
                fans[v].insert(normals[i]);
        }
        std::map<RigPoint,RigPoint> resolved;
        for(auto& [v,fan]:fans){
            if(fan.size()<2||fan.size()>8)continue;
            RigPoint sum{};
            bool smoothFan=true;
            for(auto& n:fan){
                for(int j=0;j<3;++j)sum[j]+=n[j];
                for(auto& m:fan)if(dot(n,m)<.97f){
                    bool mirrored=std::abs(v[0])<tol&&std::abs(n[0]+m[0])<.001f&&
                                  std::abs(n[1]-m[1])<.001f&&std::abs(n[2]-m[2])<.001f;
                    if(fan.size()!=2||!mirrored||dot(n,m)<.65f||n[2]>-.8f)smoothFan=false;
                }
            }
            float len=std::sqrt(dot(sum,sum));
            if(!smoothFan||!(len>.1f))continue;
            for(float& x:sum)x/=len;
            resolved[v]=sum;
        }
        for(auto& [i,n]:faceRim){
            auto v=face.vertices[i];
            if(resolved.contains(v)&&binding(face.skin[i],plan)==binding(face.skin[points.at(v)],plan))
                n=resolved[v];
        }
        for(size_t i=0;i<paired.size();++i)
            if(paired[i]>=0&&shared.contains(face.vertices[paired[i]]))rims[&body][int(i)]=faceRim.at(paired[i]);
    }
    size_t join(const ExternalPart& p,std::vector<RigPoint>& normals,
                const std::vector<unsigned char>* skin=nullptr)const{
        auto rim=find(p);
        if(!rim||(skin&&skin->size()!=p.vertices.size()))return 0;
        size_t count=0;
        for(auto& [i,n]:*rim)if(!skin||(*skin)[i]){
            if(normals.empty())normals=p.normals;
            normals.at(i)=n;
            ++count;
        }
        return count;
    }
    // A rigid head rim can meet a mostly neck-bound row directly below
    // the occiput. Looking up compresses that strip into a ledge. Ease
    // the drop across both intervals while pinning the rim and lower row.
    size_t easeNape(const ExternalPart& p,const RigPlan& plan,std::vector<RigWeight>& out)const{
        auto rim=find(p);
        if(!p.neckSurface||!rim||p.skin.size()!=p.vertices.size())return 0;
        auto bone=[&](int i,int slot,const char* name){
            int b=p.skin[i].index[slot];
            return size_t(b)<plan.targets.size()&&plan.targets[b]==name;
        };
        auto pair=[&](int i){
            const auto& w=p.skin[i];
            return w.weight[0]>.5f&&w.weight[1]>0&&w.weight[2]==0&&w.weight[3]==0&&
                   bone(i,0,"Neck")&&bone(i,1,"Head");
        };
        struct Rows { int above=-1,below=-1; };
        // FBX has a separate corner for each triangle. Resolve the same
        // two neighbours for every copy of a point before changing weights.
        std::map<RigPoint,Rows> rows;
        for(size_t k=0;k+2<p.triangles.size();k+=3)for(int j=0;j<3;++j){
            int i=p.triangles[k+j];
            auto v=p.vertices.at(i);
            if(v[2]>=-.024f||std::abs(v[0])>=.029f||rim->contains(i)||!pair(i))continue;
            auto& row=rows[v];
            auto distance=[&](int a){
                auto q=p.vertices[a];
                float x=q[0]-v[0],z=q[2]-v[2];
                return x*x+z*z;
            };
            for(int l=1;l<=2;++l){
                int a=p.triangles[k+(j+l)%3];
                float dy=p.vertices.at(a)[1]-v[1];
                if(std::abs(dy)<.004f||std::abs(dy)>.020f||distance(a)>.012f*.012f)continue;
                if(dy>0){
                    if(!rim->contains(a)||!bone(a,0,"Head")||p.skin[a].weight[0]<.999f)continue;
                }else if(rim->contains(a)||!pair(a)||p.skin[a].weight[1]>p.skin[i].weight[1])continue;
                int& neighbor=dy>0?row.above:row.below;
                if(neighbor<0||distance(a)<distance(neighbor))neighbor=a;
            }
        }
        size_t count=0;
        for(size_t i=0;i<p.skin.size();++i){
            auto v=p.vertices[i];
            auto it=rows.find(v);
            if(it==rows.end()||rim->contains(int(i))||!pair(int(i)))continue;
            auto [a,b]=it->second;
            if(a<0||b<0)continue;
            float t=(v[1]-p.vertices[b][1])/(p.vertices[a][1]-p.vertices[b][1]);
            float target=std::lerp(p.skin[b].weight[1],1.f,t);
            // Keep 35% of the source bend. A full linear replacement
            // transfers the pinching to the next strip under head turns.
            float amount=.65f*smooth((-.013f-v[2])/.019f);
            float head=p.skin[i].weight[1];
            if(target-head<.12f||amount<=0)continue;
            if(out.empty())out=p.skin;
            auto& w=out.at(i);
            w.weight[1]=std::lerp(head,std::min(.7f,target),amount);
            w.weight[0]=1-w.weight[1];
            if(w.weight[0]<w.weight[1]){
                std::swap(w.weight[0],w.weight[1]);std::swap(w.index[0],w.index[1]);
            }
            ++count;
        }
        return count;
    }
    // Extend only into the adjacent underside, never across the mouth
    // or onto the front of the chin. Keep stronger existing shading.
    void feather(const ExternalPart& p,float lip,std::vector<float>& weights,
                 const std::vector<RigPoint>& fitted)const{
        auto rim=find(p);
        if(!rim||weights.size()!=p.vertices.size()||fitted.size()!=weights.size())return;
        std::map<RigPoint,float> fade;
        for(auto& [i,n]:*rim)fade[p.vertices[i]]=1;
        for(size_t k=0;k+2<p.triangles.size();k+=3)for(int a=0;a<3;a++){
            int j=p.triangles[k+a];
            if(!rim->contains(j))continue;
            for(int b=0;b<3;b++){
                int i=p.triangles[k+b];
                auto v=p.vertices[i];
                if(v[1]>lip-.004f||p.normals[i][1]>-.55f||v[2]>.062f)continue;
                float d=0;
                for(int axis=0;axis<3;++axis){float dx=p.vertices[j][axis]-v[axis];d+=dx*dx;}
                if(d<.012f*.012f)fade[v]=std::max(fade[v],smooth((.012f-std::sqrt(d))/.007f));
            }
        }
        // The donor's low-R underside continues behind the jaw sample
        // volume. A one-ring fade leaves a lit wedge on denser side faces.
        // Follow connected, downward-facing skin across duplicated corners.
        // Only the mask changes here. Never rotate normals toward the camera.
        std::map<RigPoint,std::vector<int>> neighbors;
        std::vector<float> support(weights.size());
        std::vector<RigPoint> pending;
        for(auto& [i,n]:*rim)if(n[1]<-.55f)pending.push_back(p.vertices[i]);
        if(!pending.empty()){
            for(size_t i=0;i<weights.size();++i){
                auto v=p.vertices[i],n=fitted[i];
                float height=smooth((lip+.018f-v[1])/.012f);
                float depth=smooth((.042f-v[2])/.019f)*smooth((v[2]+.022f)/.015f);
                support[i]=height*depth*smooth((-.60f-n[1])/.20f)*smooth((.32f-n[2])/.23f);
            }
            for(size_t k=0;k+2<p.triangles.size();k+=3)for(int a=0;a<3;a++){
                int i=p.triangles[k+a];
                if(support[i]<=0&&!rim->contains(i))continue;
                for(int b=0;b<3;b++){
                    int j=p.triangles[k+b];
                    if(i!=j&&support[j]>0)neighbors[p.vertices[i]].push_back(j);
                }
            }
            while(!pending.empty()){
                auto v=pending.back();pending.pop_back();
                auto it=neighbors.find(v);
                if(it==neighbors.end())continue;
                for(int j:it->second){
                    auto q=p.vertices[j];
                    fade[q]=std::max(fade[q],support[j]);
                    pending.push_back(q);
                }
                neighbors.erase(it);
            }
        }
        for(size_t i=0;i<weights.size();++i)if(auto it=fade.find(p.vertices[i]);it!=fade.end())
            weights[i]=std::max(weights[i],it->second);
    }
};

// Centre and 10..90% width of the native DefMap red transition (mm).
// Sections every 4 mm from the sagittal plane, relative to the lowest
// chin point, sampled on m_fce slots 2 and 8. The donor mesh is readable
// even when Unity keeps the texture on the GPU only.
struct JawContour {
    float bottom{},tip{},span{},lip{},reference{};
    static JawContour measure(const std::vector<RigPoint>& pts,float mouth){
        JawContour c;c.bottom=2;c.lip=mouth;
        for(auto v:pts)if(std::abs(v[0])<.015f&&v[2]>.035f&&v[1]<c.bottom){
            c.bottom=v[1];c.tip=v[2];
        }
        if(!(c.bottom>1&&c.bottom<1.85f&&c.tip>.04f&&c.tip<.12f&&mouth>c.bottom+.009f))return {};
        float left=0,right=0;
        for(auto v:pts)if(v[1]<=c.bottom+.016f&&v[1]>=c.bottom-.001f&&
                           v[2]>.022f&&v[2]<c.tip+.015f&&std::abs(v[0])<.048f){
            left=std::max(left,-v[0]);right=std::max(right,v[0]);
        }
        if(std::min(left,right)<.02f||std::abs(left-right)>.008f)return {};
        c.span=(left+right)*.5f;
        c.reference=std::clamp((c.tip-.05285f)/.00592f,0.f,1.f);
        return c;
    }
    float scale()const{return std::clamp(span/std::lerp(.0335f,.0345f,reference),.8f,1.2f);}
    // A single rounded depth contour across the exposed underside. Multiplying
    // the donor mask by a second ramp, then taking a lateral maximum, produced
    // a second half-light crossing where the two ramps exchanged dominance.
    float frontShade(RigPoint v,float prior)const{
        if(!span)return prior;
        float x=std::abs(v[0])/span,h=(v[1]-bottom)/span;
        // Ease out of lip protection before the cheek rises to mouth height.
        // A hard max between these fades can put a notch on wide faces.
        float oral=smooth((v[1]-lip+.013f)/.008f)*smooth((.90f-x)/.28f);
        float reach=smooth((1.85f-x)/.50f)*smooth((v[2]-.006f)/.010f)*
                    smooth((.48f+.42f*x+.12f*x*x-h)/.22f)*smooth((h+.12f)/.10f)*
                    (1-oral);
        float depth=(tip-v[2])/span;
        float center=.31f+.81f*(std::sqrt(x*x+.45f*.45f)-.45f);
        return std::lerp(prior,smooth(.5f+(depth-center)/.28f),reach);
    }
    // Interpolate the two measured profiles by the native chin depth.
    // All targets share these measurements. Never use a card or pose ID.
    std::array<float,2> boundary(float x)const{
        constexpr float shallow[]{-.64f,-2.22f,-5.46f,-9.15f,-12.93f,-16.89f,-20.77f,-24.22f,-27.40f,-30.40f,-33.41f};
        constexpr float deep[]{1.10f,-1.09f,-4.54f,-8.27f,-12.47f,-16.57f,-20.32f,-23.74f,-27.10f,-30.59f,-34.25f};
        constexpr float narrow[]{1.f,1.14f,1.11f,1.19f,1.40f,1.39f,1.30f,1.27f,1.23f,1.18f,.96f};
        constexpr float wide[]{.98f,1.09f,1.05f,1.25f,1.54f,1.48f,1.42f,1.45f,1.54f,1.44f,1.36f};
        float s=scale(),u=std::min(10.f,std::abs(x)/(.004f*s));
        int i=std::min(9,int(u));
        auto interp=[&](auto a,auto b){
            return std::lerp(std::lerp(a[i],a[i+1],u-i),std::lerp(b[i],b[i+1],u-i),reference);
        };
        return {tip+.001f*s*interp(shallow,deep),.001f*interp(narrow,wide)};
    }
    float influence(RigPoint v)const{
        if(!span)return 0;
        float x=std::abs(v[0]),h=v[1]-bottom;
        // Stay in the lower envelope. Interior oral surfaces can project
        // onto the underside in XZ, even when their UV islands are distinct.
        float rise=.32f*x+4.f*x*x/scale();
        return smooth((.042f-x/scale())/.009f)*smooth((rise+.010f-h)/.006f)*
            smooth((h+.004f)/.003f)*smooth((v[2]-.016f)/.008f)*
            std::max(smooth((lip-v[1]-.005f)/.008f),smooth((x-.024f)/.010f));
    }
    // Read the existing half-light line at the outer end of each fade.
    // Work in model space so UV splits and mirrored islands agree.
    std::array<float,2> sideDepths(const ExternalPart& p,const std::vector<float>& weights)const{
        std::array<float,2> depths{};
        const float edge=.042f*scale(),outer=boundary(edge)[0];
        for(size_t k=2;k<p.triangles.size();k+=3){
            RigPoint cross[2];int count=0;
            for(int j=0;j<3;++j){
                int a=p.triangles[k-2+j],b=p.triangles[k-2+(j+1)%3];
                float wa=weights.at(a),wb=weights.at(b);
                if((wa<.5f)==(wb<.5f))continue;
                float u=(.5f-wa)/(wb-wa);
                for(int d=0;d<3;++d)
                    cross[count][d]=std::lerp(p.vertices[a][d],p.vertices[b][d],u);
                ++count;
            }
            if(count!=2||cross[0][0]==cross[1][0])continue;
            for(int side=0;side<2;++side){
                float u=((side?edge:-edge)-cross[0][0])/(cross[1][0]-cross[0][0]);
                if(u<0||u>1)continue;
                float h=std::lerp(cross[0][1],cross[1][1],u)-bottom;
                float z=std::lerp(cross[0][2],cross[1][2],u);
                // A deeper continuation already recedes in the right direction.
                if(h>=0&&h<.034f&&z>std::max(.016f,outer)&&z<tip)
                    depths[side]=std::max(depths[side],z);
            }
        }
        return depths;
    }
    float sample(RigPoint v,float prior,const std::array<float,2>& depths={})const{
        float t=influence(v);
        if(t<=0)return prior;
        auto [z,width]=boundary(v[0]);
        // Blending two offset, steep masks can make their midpoint jump
        // backwards. Join the depths first, only inside the lateral fade.
        float end=depths[v[0]>0],s=scale(),x=std::abs(v[0])/s;
        if(end>0&&x>.033f){
            float u=std::clamp((x-.033f)/.009f,0.f,1.f);
            z=std::lerp(boundary(.033f*s)[0],end,u);
        }
        // smoothstep crosses 10% and 90% at .196 and .804.
        return std::lerp(prior,smooth(.5f+(z-v[2])*.6084f/width),t);
    }
};

// Some meshes fold several rows of posterior skin into one bilinear
// footprint. Only permit a rim edge to cover texels entirely owned by
// its own patch. A UV chart or an isolated corner cannot prove adjacency.
inline std::vector<int> rearPatches(const ExternalPart& p,const JawSeam::Corners& rim,
                                    float rear,float top){
    using Key=std::pair<RigPoint,std::array<float,2>>;
    using Edge=std::pair<Key,Key>;
    auto edges=[&](size_t k,auto visit){
        Key v[3];
        for(int j=0;j<3;++j){
            int i=p.triangles[k+j];
            v[j]={p.vertices.at(i),p.uv.at(i)};
        }
        for(int j=0;j<3;++j)if(v[j]!=v[(j+1)%3])visit(std::minmax(v[j],v[(j+1)%3]));
    };
    std::map<Edge,std::vector<size_t>> incident;
    std::vector<size_t> seeds,pending;
    std::vector<int> patch(p.triangles.size()/3);
    if(p.normals.size()!=p.vertices.size())return patch;
    for(size_t k=0;k+2<p.triangles.size();k+=3){
        bool underside=true,local=true;
        int shared=0;
        for(int j=0;j<3;++j){
            int i=p.triangles[k+j];
            auto v=p.vertices.at(i);
            if(v[2]>=0||v[1]>top+.6f*rear||p.normals[i][1]>-.6f)underside=false;
            if(v[2]>=0||v[1]>top+.012f||std::abs(v[0])>=.051f||v[2]<=-.077f)local=false;
            if(rim.contains(i))++shared;
        }
        if(!underside&&!(shared&&local))continue;
        edges(k,[&](const Edge& e){incident[e].push_back(k);});
        if(shared>=2)seeds.push_back(k);
    }
    int id=0;
    for(size_t seed:seeds)if(!patch[seed/3]){
        patch[seed/3]=++id;
        pending.push_back(seed);
        while(!pending.empty()){
            size_t k=pending.back();pending.pop_back();
            edges(k,[&](const Edge& e){
                auto it=incident.find(e);
                if(it==incident.end())return;
                for(size_t j:it->second)if(!patch[j/3]){
                    patch[j/3]=id;
                    pending.push_back(j);
                }
                incident.erase(it);
            });
        }
    }
    return patch;
}

// A neck can use a tiny island inside a full costume atlas. Resolve the
// first row below a verified shared edge before bilinear sampling erases
// it. Other body parts and unrelated islands keep the original budget.
inline int neckFieldSide(const ExternalPart& p,const JawSeam::Corners* rim,size_t budget){
    if(!rim||rim->empty()||p.uv.size()!=p.vertices.size())return 256;
    int side=256;
    for(size_t k=0;k+2<p.triangles.size();k+=3)for(int j=0;j<3;++j){
        int a=p.triangles[k+j],b=p.triangles[k+(j+1)%3],c=p.triangles[k+(j+2)%3];
        if(!rim->contains(a)||!rim->contains(b)||rim->contains(c))continue;
        auto u=p.uv.at(a),v=p.uv.at(b),w=p.uv.at(c);
        float x=v[0]-u[0],y=v[1]-u[1],len=std::hypot(x,y);
        if(!(len>1e-6f))continue;
        float h=std::abs(x*(w[1]-u[1])-y*(w[0]-u[0]))/len;
        if(!(h>1e-6f))continue;
        while(side<1024&&h*side<4.f&&size_t(side)*side*4<=budget)side*=2;
        if(side==1024)return side;
    }
    return side;
}

// A single control channel in the source atlas. Use triangles, not
// vertex splats. Protect other islands and conflicting mirrored UVs.
inline std::vector<float> field(const ExternalPart& p,const std::vector<float>& weights,int side=256,
                                const JawSeam::Corners* rim=nullptr,const JawContour* contour=nullptr,
                                bool repeatTiles=false){
    if(side<8||(side>512&&side!=1024)||p.vertices.size()!=p.uv.size()||weights.size()!=p.uv.size()||
       std::none_of(weights.begin(),weights.end(),[](float w){return w>0;}))return {};
    std::vector<float> values(side*side,-1);
    const auto depths=contour&&contour->span?contour->sideDepths(p,weights):std::array<float,2>{};
    // The rear underside may occupy less than one texel between the
    // neck and the next vertex row. Continue the shade in surface space
    // instead of extrapolating the mask from those sparse corners.
    float rear=0,top=0,depthLimit=0,rimHeight=0;
    if(rim&&contour&&contour->span)for(auto& [i,n]:*rim){
        auto v=p.vertices[i];
        if(v[2]<0){
            depthLimit=std::max(depthLimit,-v[2]);
            rimHeight=std::max(rimHeight,v[1]);
        }
        if(v[2]<0&&n[1]<-.55f){
            rear=std::max(rear,-v[2]);
            top=std::max(top,v[1]);
        }
    }
    struct Footprint {bool narrow{};int owner{};};
    std::vector<Footprint> compressed;
    std::vector<int> patch;
    if(depthLimit>.016f){
        compressed.resize(values.size());
        patch=rearPatches(p,*rim,depthLimit,rimHeight);
    }
    const RigMorph* mouth=nullptr;
    if(contour&&contour->span)for(auto& m:p.morphs)
        if(m.name=="mouth_024"&&m.delta.size()==weights.size()){mouth=&m;break;}
    size_t budget=values.size()*32;
    for(size_t k=2;k<p.triangles.size();k+=3){
        int i=p.triangles[k-2],j=p.triangles[k-1],l=p.triangles[k];
        auto a=p.uv.at(i),b=p.uv.at(j),c=p.uv.at(l);
        // Some body atlases put a separate island in the next repeat.
        // Translate all three corners together, never wrap a crossing edge.
        // Rasterize even zero-weight islands so overlapping texels stay safe.
        if(repeatTiles&&!rim&&!contour)for(int axis=0;axis<2;++axis){
            float tile=std::floor(std::min({a[axis],b[axis],c[axis]}));
            if(tile!=0&&std::max({a[axis],b[axis],c[axis]})<=tile+1.f){
                a[axis]-=tile;b[axis]-=tile;c[axis]-=tile;
            }
        }
        for(auto v:{&a,&b,&c})for(float& x:*v){
            if(!(x>=-.001f&&x<=1.001f))return {};
            x=x*side-.5f;
        }
        float u=b[0]-a[0],v=b[1]-a[1],s=c[0]-a[0],t=c[1]-a[1],det=u*t-v*s;
        if(std::abs(det)<1e-6f)continue;
        bool underside=rear>.016f&&p.normals.size()==p.vertices.size()&&
            std::max({weights[i],weights[j],weights[l]})>0&&
            std::max({p.normals[i][1],p.normals[j][1],p.normals[l][1]})<-.45f;
        // UV altitude below one texel. Only these slivers need to opt
        // out of dilation; normal UV islands keep their original border.
        bool narrow=det*det<std::max({u*u+v*v,s*s+t*t,(u-s)*(u-s)+(v-t)*(v-t)});
        int x0=std::max(0,int(std::min({a[0],b[0],c[0]})));
        int x1=std::min(side-1,int(std::max({a[0],b[0],c[0]})));
        int y0=std::max(0,int(std::min({a[1],b[1],c[1]})));
        int y1=std::min(side-1,int(std::max({a[1],b[1],c[1]})));
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            if(!budget--)return {};
            float dx=x-a[0],dy=y-a[1],r=(dx*t-dy*s)/det,q=(u*dy-v*dx)/det;
            if(r<0||q<0||r+q>1)continue;
            float w=weights[i]*(1-r-q)+weights[j]*r+weights[l]*q;
            if(contour&&contour->span){
                RigPoint pos;
                for(int axis=0;axis<3;axis++)
                    pos[axis]=p.vertices[i][axis]*(1-r-q)+p.vertices[j][axis]*r+p.vertices[l][axis]*q;
                float keep=1;
                if(mouth){
                    auto travel=[&](int v){auto d=mouth->delta[v];return std::sqrt(dot(d,d));};
                    float motion=travel(i)*(1-r-q)+travel(j)*r+travel(l)*q;
                    keep=smooth((.0018f-motion)/.001f);
                }
                float donor=contour->sample(pos,w,depths);
                // A shared face/neck edge must continue to sample the same
                // value on both atlases. Leave moving lip islands alone.
                float seam=0;
                if(rim)seam=(rim->contains(i)?1-r-q:0)+(rim->contains(j)?r:0)+(rim->contains(l)?q:0);
                float shade=contour->frontShade(pos,donor);
                w=std::lerp(w,std::lerp(shade,donor,std::clamp(seam,0.f,1.f)),keep);
                if(underside&&pos[2]<.016f){
                    float depth=-pos[2]/rear;
                    // Rise past the upper rim at one quarter of its depth.
                    float line=top+rear*std::min(.2f,.30f*(depth-.25f));
                    float shade=smooth(.5f+(line-pos[1])/(.1f*rear));
                    w=std::max(w,keep*smooth((.016f-pos[2])/.012f)*shade);
                }
                if(!compressed.empty()){
                    auto& flags=compressed[y*side+x];
                    if(narrow&&underside&&pos[2]<0)flags.narrow=true;
                    int id=patch[k/3];
                    if(!narrow||!id||keep<1||(flags.owner&&flags.owner!=id))flags.owner=-1;
                    else flags.owner=id;
                }
            }
            auto& old=values[y*side+x];
            old=old<0?w:std::min(old,w);
        }
    }
    if(*std::max_element(values.begin(),values.end())<=0)return {};
    auto padded=values;
    // High-resolution face charts can resolve the individual facets of
    // a coarse jaw. Filter only the transition, before seam dilation.
    // Never paint an untouched texel, lower a locked rim, or sample air.
    if(side==1024&&contour&&contour->span){
        constexpr int radius=5;
        for(int i=0;i<side*side;i++){
            float w=values[i];
            if(w<=0||w>=1)continue;
            float sum=0,total=0;
            for(int y=std::max(0,i/side-radius);y<=std::min(side-1,i/side+radius);++y)
                for(int x=std::max(0,i%side-radius);x<=std::min(side-1,i%side+radius);++x){
                    float sample=values[y*side+x];
                    if(sample<0)continue;
                    float weight=float((radius+1-std::abs(y-i/side))*(radius+1-std::abs(x-i%side)));
                    sum+=weight*sample;total+=weight;
                }
            padded[i]=std::lerp(w,sum/total,smooth(std::min(w,1-w)*8.f));
        }
    }
    auto border=[&](int i){return !compressed.empty()&&compressed[i].narrow?0.f:values[i];};
    for(int i=0;i<side*side;i++)if(values[i]<0){
        float value=0;
        if(i%side)value=std::max(value,border(i-1));
        if(i%side<side-1)value=std::max(value,border(i+1));
        if(i>=side)value=std::max(value,border(i-side));
        if(i+side<side*side)value=std::max(value,border(i+side));
        padded[i]=value;
    }
    // A bilinear lookup at an island boundary spans up to four texels.
    // Cover the shared edges on each atlas independently. Respect the
    // conservative minimum above where other islands share these UVs.
    if(rim)for(size_t k=0;k+2<p.triangles.size();k+=3)for(int j=0;j<3;++j){
        int a=p.triangles[k+j],b=p.triangles[k+(j+1)%3];
        if(!rim->contains(a)||!rim->contains(b)||weights[a]<.99f||weights[b]<.99f)continue;
        auto u=p.uv[a],v=p.uv[b];
        // Sweep each texel column's bilinear footprint. Fixed steps can
        // skip a diagonally crossed cell, leaving a bright dot mid-edge.
        if(u[0]>v[0])std::swap(u,v);
        float x=u[0]*side-.5f,y=u[1]*side-.5f,dx=(v[0]-u[0])*side,dy=(v[1]-u[1])*side;
        for(int c=int(std::floor(x));c<=int(std::ceil(x+dx));++c){
            float lo=dx>0?std::clamp((c-1-x)/dx,0.f,1.f):0;
            float hi=dx>0?std::clamp((c+1-x)/dx,0.f,1.f):1;
            float aY=y+lo*dy,bY=y+hi*dy;
            for(int r=int(std::floor(std::min(aY,bY)));r<=int(std::ceil(std::max(aY,bY)));++r){
                if(!budget--)return {};
                // A repeated sampler can also read the opposite gutter.
                // Never paint over an occupied island on that side.
                int idx=((r+side)%side)*side+(c+side)%side;
                bool sameSkin=!compressed.empty()&&patch[k/3]&&compressed[idx].owner==patch[k/3];
                if(values[idx]<0||(r>=0&&r<side&&c>=0&&c<side&&(values[idx]>.5f||sameSkin)))padded[idx]=1;
            }
        }
    }
    return padded;
}

// Compare the lower face in a chin-relative frame. Keep the underside
// separate from the frontal surface even where both project to the same XY.
struct Jaw {
    struct Sample {float x,y,z;RigPoint n;};
    std::vector<Sample> samples;
    JawContour donor;
    float nativeDepth{};
    static bool landmark(const std::vector<RigPoint>& points,float& chin,float& depth){
        chin=2;depth=0;
        for(auto p:points)if(std::abs(p[0])<.015f&&p[2]>.035f)chin=std::min(chin,p[1]);
        if(!(chin>1&&chin<1.85f))return false;
        for(auto p:points)if(std::abs(p[0])<.015f&&p[1]<=chin+.010f)depth=std::max(depth,p[2]);
        return depth>.04f&&depth<.14f;
    }
    void prepare(const std::vector<RigPoint>& points,const std::vector<RigPoint>& normals,
                 const std::set<int>& skin){
        samples.clear();donor={};
        if(skin.size()<100||points.size()!=normals.size())return;
        std::vector<RigPoint> verts;
        for(int i:skin)verts.push_back(points.at(i));
        float chin,depth;
        if(!landmark(verts,chin,depth))return;
        donor=JawContour::measure(verts,chin+.05f);nativeDepth=depth;
        for(int i:skin){
            auto p=points[i],n=normals[i];
            if(p[1]>chin+.035f||p[1]<chin-.005f||p[2]<.016f||n[1]>-.12f||std::abs(p[0])>.065f)continue;
            if(p[0]<0)n[0]=-n[0];
            samples.push_back({std::abs(p[0]),p[1]-chin,p[2]-depth,n});
        }
        if(samples.size()<60)samples.clear();
    }
    size_t fit(const ExternalPart& p,std::vector<RigPoint>& normals,std::vector<float>& underside,
               float lipHeight,float strength=.65f,JawContour* contour=nullptr,
               const std::vector<unsigned char>* skin=nullptr)const{
        if(contour)*contour={};
        float chin,depth;
        if((skin&&skin->size()!=p.vertices.size())||samples.empty()||normals.size()!=p.vertices.size()||!landmark(p.vertices,chin,depth))return 0;
        if(contour&&donor.span){
            *contour=JawContour::measure(p.vertices,lipHeight);
            contour->reference=donor.reference;
        }
        underside.assign(normals.size(),0);
        const RigMorph* mouth=nullptr;
        if(contour&&contour->span)for(auto& m:p.morphs)
            if(m.name=="mouth_024"&&m.delta.size()==normals.size()){mouth=&m;break;}
        size_t matched=0;
        for(size_t i=0;i<normals.size();++i){
            if(skin&&!(*skin)[i])continue;
            auto v=p.vertices[i];float x=std::abs(v[0]),h=v[1]-chin,z=v[2]-depth;
            auto& n=normals[i];
            if(x>.065f||h<-.005f||h>.034f||v[2]<.015f||n[1]>=-.08f)continue;
            float taper=smooth((.034f-h)/.015f)*smooth((.065f-x)/.018f)*smooth((-.08f-n[1])/.2f);
            // Keep the lip seam and the central oral region out of the
            // sampled field, including models with unusually short chins.
            taper*=std::max(smooth((x-.022f)/.012f),smooth((lipHeight-v[1]-.004f)/.009f));
            if(!(taper>0))continue;
            // Match normals at equal signed distance to the measured
            // transition, not equal depth relative to the protruding lip.
            if(contour&&contour->span&&(!mouth||dot(mouth->delta[i],mouth->delta[i])<.0018f*.0018f)){
                float t=contour->influence(v);
                float lateral=x*donor.span/contour->span;
                float distance=v[2]-contour->boundary(x)[0];
                t*=smooth((.013f-std::abs(distance))/.008f);
                z=std::lerp(z,donor.boundary(lateral)[0]+distance-nativeDepth,t);
                x=std::lerp(x,lateral,t);
            }
            RigPoint sum{};float mass=0;
            for(auto& s:samples){
                float dx=(s.x-x)/.014f,dy=(s.y-h)/.009f,dz=(s.z-z)/.012f;
                float w=1-dx*dx-dy*dy-dz*dz;
                if(w<=0)continue;
                w*=w;mass+=w;
                for(int j=0;j<3;j++)sum[j]+=w*s.n[j];
            }
            if(mass<.4f)continue;
            float length=std::sqrt(dot(sum,sum));
            if(!(length>.7f*mass))continue;
            for(auto& c:sum)c/=length;
            sum[0]*=std::clamp(v[0]/.008f,-1.f,1.f);
            if(dot(n,sum)<=.1f||(strength>0&&!blend(n,sum,strength*taper)))continue;
            // Native underside samples have depressed R, but G stays
            // neutral. Do not cast dark texels onto lips or frontal skin.
            underside[i]=taper*smooth((-.64f-n[1])/.26f)*smooth((.72f-n[2])/.48f);
            ++matched;
        }
        return matched;
    }
};

// On a shared atlas, a bone alone cannot distinguish bare arms from
// bracelets, sleeves or gloves. Read only the original base colour.
inline std::vector<unsigned char> sample(const ExternalPart& part,const unsigned char* rgba,int w,int h){
    if(!rgba||w<=0||h<=0||part.uv.size()!=part.vertices.size())return {};
    std::vector<unsigned char> skin;
    skin.reserve(part.uv.size());
    for(auto uv:part.uv){
        float u=uv[0],v=uv[1];
        if(!(u>=0&&u<=1&&v>=0&&v<=1)){skin.push_back(0);continue;}
        auto p=rgba+4*(size_t(std::min(h-1,int(v*h)))*w+std::min(w-1,int(u*w)));
        skin.push_back(p[3]>=220&&p[0]>135&&p[0]>p[1]+9&&p[1]+3>=p[2]&&
                       p[2]>65&&p[0]-p[1]<90&&p[1]-p[2]<46);
    }
    return skin;
}

// The fitted rig is in a T pose. Recover pivots from orthogonal bind
// matrices, declining other coordinate systems instead of guessing a scale.
inline bool pivot(const TargetRig& target,const std::string& key,RigPoint& p){
    auto it=target.find(key);
    if(it==target.end())return false;
    const auto& m=it->second.bind;
    RigPoint t{m[12],m[13],m[14]};
    for(int i=0;i<3;++i){
        RigPoint col{m[4*i],m[4*i+1],m[4*i+2]};
        float d=dot(col,col);
        if(!(d>1e-6f))return false;
        for(int j=0;j<i;++j){
            RigPoint other{m[4*j],m[4*j+1],m[4*j+2]};
            if(std::abs(dot(col,other))>.001f*std::sqrt(d*dot(other,other)))return false;
        }
        p[i]=-dot(col,t)/d;
        if(!std::isfinite(p[i]))return false;
    }
    return true;
}

// The donor's zero-red throat is a painted cel-shading bias. Only the
// downward-facing join under the jaw should inherit it. A vertical or
// upturned neck must remain responsive to the scene light at any height.
inline float jawUnderside(float height,float chin,const RigPoint& normal){
    return smooth((height-chin+.005f)/.01f)*smooth((-normal[1]-.35f)/.5f);
}
struct Body {
    std::vector<float> coverage,neck;
    size_t wrists{},elbows{},throat{};
    void fit(const ExternalPart& p,const RigPlan& plan,const TargetRig& target,
             const std::vector<unsigned char>* skin,float chin,std::vector<RigPoint>& normals,
             float wristStrength=.38f,float elbowStrength=.38f,bool neckOnly=false){
        size_t count=p.vertices.size();
        if(count!=p.skin.size()||count!=p.normals.size()||
           (skin&&skin->size()!=count)||(!normals.empty()&&normals.size()!=count))return;
        struct Band {RigPoint elbow,wrist;float scale{};};
        Band bands[2]{};
        std::vector<int> bones(plan.targets.size(),-1);
        for(int side=0;side<2;++side){
            std::string prefix=side?"Right":"Left";
            auto& b=bands[side];
            if(!pivot(target,prefix+"ForeArm",b.elbow)||!pivot(target,prefix+"Hand",b.wrist))continue;
            float length=std::abs(b.elbow[0]-b.wrist[0]);
            if(length<.13f||length>.32f||std::abs(b.elbow[1]-b.wrist[1])>.005f||
               std::abs(b.elbow[2]-b.wrist[2])>.005f)continue;
            b.scale=length/.206f;
            for(size_t j=0;j<bones.size();++j){
                const auto& key=plan.targets[j];
                if(!key.starts_with(prefix))continue;
                auto name=key.substr(prefix.size());
                if(name=="Arm"||name=="Arm_H"||name=="Arm_Roll_H"||name=="ForeArm"||
                   name=="ForeArm_H"||name=="ForeArm_Roll_H"||name=="Hand")bones[j]=side;
            }
        }
        for(size_t i=0;i<count;++i){
            if(skin&&!(*skin)[i])continue;
            auto v=p.vertices[i];auto& w=p.skin[i];
            float amount[2]{},neckWeight=0;
            for(int j=0;j<4;++j)if(w.weight[j]>0){
                int k=w.index[j],side=bones.at(k);
                if(side>=0)amount[side]+=w.weight[j];
                if(plan.targets[k]=="Head"||plan.targets[k]=="Neck")neckWeight+=w.weight[j];
            }
            // Evaluate both sides of a neck split in the same bind frame.
            // Fade R into the chest before returning G to the atlas default.
            if(neckWeight>.05f&&chin>1&&chin<1.85f&&std::abs(v[0])<.051f&&
               v[1]>chin-.078f&&v[1]<chin+.041f&&v[2]>-.077f&&v[2]<.05f){
                if(neck.empty())neck.resize(count);
                if(coverage.empty())coverage.resize(count);
                coverage[i]=smooth((v[1]-chin+.078f)/.021f);
                neck[i]=jawUnderside(v[1],chin,p.normals.at(i));
                ++throat;
                continue;
            }
            if(p.neckSurface||neckOnly)continue;
            int side=amount[1]>amount[0];
            if(amount[side]<.96f)continue;
            auto& b=bands[side];
            float dx=(std::abs(v[0])-std::abs(b.wrist[0]))/b.scale;
            bool wrist=dx>-.08f;
            auto center=wrist?b.wrist:b.elbow;
            float axial=wrist?std::max(-dx/.032f,dx/.009f):std::abs(v[0]-center[0])/(.044f*b.scale);
            if(!(axial<1))continue;
            float y=v[1]-center[1],z=v[2]-center[2],r=std::sqrt(y*y+z*z);
            if(!(r>b.scale*(wrist?.009f:.012f)&&r<b.scale*(wrist?.028f:.039f)))continue;
            float t=smooth((1-axial)/.42f);
            RigPoint radial{0,y/r,z/r};
            if(!wrist){
                // Native exposed elbow, second harmonic fit of the direction
                // around the forearm axis. Reflect only X on the other arm.
                float c=y/r,s=z/r,c2=c*c-s*s,s2=2*c*s;
                radial={std::copysign(1.f,v[0])*(-.019f-.013f*c-.023f*c2+.014f*s2),
                        .046f+.920f*c+.055f*s-.090f*c2+.020f*s2,
                        -.020f+.057f*c+1.053f*s-.031f*c2-.007f*s2};
                float len=std::sqrt(dot(radial,radial));
                for(auto& x:radial)x/=len;
            }
            auto n=normals.empty()?p.normals[i]:normals[i];
            float strength=wrist?wristStrength:elbowStrength;
            if(dot(n,radial)<.6f||(strength>0&&!blend(n,radial,strength*t)))continue;
            if(coverage.empty())coverage.resize(count);
            if(normals.empty())normals=p.normals;
            normals[i]=n;coverage[i]=t;
            ++(wrist?wrists:elbows);
        }
    }
};

inline unsigned char encode(float linear){
    if(linear==0)return 0;
    if(linear==128||linear==127.5f)return 188;
    float x=std::clamp(linear/255.f,0.f,1.f);
    return static_cast<unsigned char>(255.f*(x<=.0031308f?12.92f*x:1.055f*std::pow(x,1/2.4f)-.055f)+.5f);
}
inline std::array<unsigned char,4> definition(float red,float green){
    return {encode(red),encode(green),0,0};
}
} // namespace GakuActors::SkinLight
