#pragma once
#include "ExternalStrands.hpp"
#include "ExternalProportion.hpp"
#include <map>

namespace GakuActors {
// Native Swing owns the pose. Resolve residual contacts and strain across connected
// skirt triangles, pinning non-skirt corners to their original skin.
struct ExternalPanelFit : ExternalCloth {
    std::vector<float> mobility,limits;
    size_t stretched{},remaining{};
    float worst{},result{};
    struct Thigh {int bone;P hip,knee;float radius;};
    std::vector<Thigh> thighs;
    size_t guarded{},reach{},reoriented{},flipped{},checked{};
    struct Pair {size_t a,b;P gap;};
    std::vector<Pair> lining;
    size_t splitBefore{},splitAfter{};
    void pairLining(){
        std::multimap<float,size_t> byX;
        std::vector<P> n(faces.size()),centres(faces.size());
        std::set<std::pair<size_t,size_t>> links;
        for(size_t f=0;f<faces.size();++f){
            auto [a,b,c]=faces[f];
            if(std::min({mobility[a],mobility[b],mobility[c]})<.95f)continue;
            auto p=cloth[a].rest,q=cloth[b].rest,r=cloth[c].rest;
            auto normal=n[f]=unit(cross(sub(q,p),sub(r,p)));
            auto centre=centres[f]=mul(add(add(p,q),r),1/3.f);
            for(auto it=byX.lower_bound(centre[0]-.007f);it!=byX.end()&&it->first<=centre[0]+.007f;++it){
                auto g=it->second;
                if(dot(normal,n[g])>-.94f)continue;
                auto dist=dot(normal,sub(centre,centres[g]));
                if(std::abs(dist)<.0001f)continue;
                for(int shift=0;shift<3;++shift){
                    bool matched=true;
                    for(int j=0;j<3;++j){
                        auto x=faces[f][j],y=faces[g][(shift+3-j)%3];
                        auto gap=sub(cloth[x].rest,cloth[y].rest);
                        if(dot(gap,gap)>.007f*.007f||dot(normal,gap)*dist<=0){matched=false;break;}
                    }
                    if(!matched)continue;
                    for(int j=0;j<3;++j)links.insert(std::minmax(faces[f][j],faces[g][(shift+3-j)%3]));
                    break;
                }
            }
            byX.emplace(centre[0],f);
        }
        for(auto [a,b]:links)lining.push_back({a,b,{}});
    }
    // Use the actual animated thigh surface only after the native Swing
    // pose and panel strain have been resolved. The capsule alone misses
    // cloth points which begin the solve on the inside of the leg.
    ExternalTorso thighShell;
    std::vector<unsigned char> boundary;
    std::vector<std::vector<size_t>> edgeNeighbours;
    std::vector<float> edgeBound;
    std::vector<P> trialLocal,bestLocal;
    std::vector<size_t> patch,check,limitsToCheck;
    std::vector<unsigned char> ring;
    void prepareContact(const ExternalRig& rig,const RigPlan& plan){
        auto& h=thighShell;
        if(thighs.empty())return;
        using Key=std::tuple<P,std::array<int,4>,std::array<float,4>>;
        std::map<Key,size_t> ids;
        for(auto& part:rig.parts){
            if(part.attachment!=ExternalPart::Attachment::None||part.skin.size()!=part.vertices.size()||ExternalStrands::strand(part))continue;
            for(size_t j=0;j+2<part.triangles.size();j+=3){
                float weight=0;bool valid=true;
                for(int k=0;k<3;++k){
                    auto& w=part.skin.at(part.triangles[j+k]);
                    for(int l=0;l<4;l++)if(w.weight[l]>0){
                        auto& name=plan.targets.at(w.index[l]);
                        if(name.ends_with("UpLeg"))weight+=w.weight[l];
                        if(name.find("Skirt")!=std::string::npos)valid=false;
                    }
                }
                if(weight<1.5f||!valid)continue;
                ExternalTorso::Tri triangle{};
                for(int k=0;k<3;++k){
                    auto i=part.triangles[j+k];
                    auto& w=part.skin[i];auto v=part.vertices[i];
                    auto [it,fresh]=ids.emplace(Key{v,std::to_array(w.index),std::to_array(w.weight)},h.samples.size());
                    if(fresh){
                        h.samples.push_back({v,w});h.points.push_back(v);
                        for(int l=0;l<4;l++)if(w.weight[l]>0)used.insert(w.index[l]);
                    }
                    triangle[k]=it->second;
                }
                h.shell.push_back(triangle);
            }
        }
        if(h.shell.empty())return;
        h.build(0,h.shell.size());
        for(auto& node:cloth)h.moved.push_back(node.rest);
        h.shift.resize(cloth.size());boundary.resize(cloth.size());
        // Preserve authored intersections such as closed underskirt fans.
        // Exclude all of their corners from both contact and propagation.
        // An identical rest position and skin binding is a sewn corner.
        // Roundoff can make two incident triangles report a false piercing.
        for(const auto& t:faces){
            bool sewn=false;
            for(auto i:t){
                const auto& node=cloth[i];
                sewn|=ids.contains(Key{node.rest,std::to_array(node.w.index),std::to_array(node.w.weight)});
            }
            if(sewn||h.hit(0,t,h.bounds(h.moved,t),14,1.f))for(auto i:t)boundary[i]=1;
        }
        for(auto& t:faces){
            bool seam=false;
            for(auto i:t)seam|=boundary[i]!=0;
            if(!seam)h.locks.push_back(t);
        }
        if(!h.locks.empty()){
            skirtShell.shell=faces;skirtShell.points=h.moved;
            skirtShell.build(0,faces.size());
        }
        h.adjacent.resize(cloth.size());edgeNeighbours.resize(cloth.size());edgeBound.resize(edges.size());
        for(size_t i=0;i<faces.size();++i)for(auto v:faces[i])h.adjacent[v].push_back(i);
        for(size_t i=0;i<edges.size();++i){
            auto [a,b]=edges[i];edgeNeighbours[a].push_back(i);edgeNeighbours[b].push_back(i);
        }
    }
    // Check the exposed face count of a contact after a local correction.
    // The eight directions sample the horizontal silhouette without
    // depending on a specific camera or stage.
    ExternalTorso skirtShell;
    static bool hidden(const ExternalTorso& h,size_t index,P p,P d){
        auto& node=h.tree[index];
        float tMin=.0002f,tMax=1.f;
        for(int k=0;k<3;++k){
            if(std::abs(d[k])<.00001f){
                if(p[k]<node.box.lo[k]||p[k]>node.box.hi[k])return false;
                continue;
            }
            float a=(node.box.lo[k]-p[k])/d[k],b=(node.box.hi[k]-p[k])/d[k];
            tMin=std::max(tMin,std::min(a,b));tMax=std::min(tMax,std::max(a,b));
            if(tMin>tMax)return false;
        }
        if(node.left)return hidden(h,node.left,p,d)||hidden(h,node.right,p,d);
        for(size_t j=node.begin;j<node.end;++j){
            auto [a,b,c]=h.shell[j];auto start=h.points[a];
            auto u=sub(h.points[b],start),v=sub(h.points[c],start),m=cross(d,v),s=sub(p,start);
            float determinant=dot(m,u);if(std::abs(determinant)<1.e-11f)continue;
            float x=dot(m,s)/determinant;if(x<0||x>1)continue;
            auto q=cross(s,u);float y=dot(q,d)/determinant;if(y<0||x+y>1)continue;
            float depth=dot(q,v)/determinant;
            if(depth>.0002f&&depth<1.f)return true;
        }
        return false;
    }
    using Facet=ExternalTorso::Tri;
    static void cut(const std::vector<P>& p,Facet edge,const std::vector<P>& q,Facet face,P& first,P& last,int& count){
        auto origin=q[face[0]],u=sub(q[face[1]],origin),v=sub(q[face[2]],origin),n=cross(u,v);
        for(int k=0;k<3;++k){
            auto a=sub(p[edge[k]],origin),b=sub(p[edge[(k+1)%3]],origin);
            float da=dot(a,n),db=dot(b,n);if(da*db>=0)continue;
            auto w=cross(sub(b,a),a);
            float x=dot(w,v)/(db-da),y=-dot(w,u)/(db-da);
            if(x<=0||y<=0||x+y>=1)continue;
            last=add(add(origin,mul(u,x)),mul(v,y));if(!count++)first=last;
        }
    }
    struct ContactAudit {float span{},total{};};
    std::vector<unsigned char> visibleFace,crossed;
    std::vector<Facet> residualFaces;
    bool exposed(size_t index,Facet t,const ExternalTorso::Box& box,bool& found,ContactAudit* audit=nullptr)const{
        auto& h=thighShell;auto& node=h.tree[index];
        if(!box.overlaps(node.box))return false;
        if(node.left){
            bool visible=exposed(node.left,t,box,found,audit);
            return found?visible:exposed(node.right,t,box,found,audit);
        }
        for(size_t j=node.begin;j<node.end;++j){
            auto f=h.shell[j];if(!box.overlaps(h.bounds(h.points,f)))continue;
            P a{},b{};int count=0;
            cut(skirtShell.points,t,h.points,f,a,b,count);cut(h.points,f,skirtShell.points,t,a,b,count);
            if(!count)continue;
            found=true;
            auto span=sub(b,a);
            if(audit)audit->total+=std::sqrt(dot(span,span));
            if(dot(span,span)<=.0002f*.0002f)return false;
            auto midpoint=mul(add(a,b),.5f);
            for(int r=0;r<8;++r){
                float phi=r*.785398163f;P ray{std::cos(phi),0,std::sin(phi)};
                if(!hidden(h,0,midpoint,ray)&&!hidden(skirtShell,0,midpoint,ray)){
                    if(audit)audit->span+=std::sqrt(dot(span,span));
                    return true;
                }
            }
            return false;
        }
        return false;
    }
    size_t exposedCount(const std::vector<P>& points,float low=-1.e9f,float high=1.e9f,ContactAudit* audit=nullptr,bool rejectNew=false){
        auto& h=skirtShell;h.points=points;
        for(size_t i=h.tree.size();i-->0;)h.refit(i);
        size_t total=0;
        if(audit&&!rejectNew)visibleFace.assign(faces.size(),0);
        for(size_t i=0;i<faces.size();++i){
            const auto& t=faces[i];
            auto box=h.bounds(points,t);
            if(box.hi[1]<low||box.lo[1]>high)continue;
            bool found=false;
            if(exposed(0,t,box,found,audit)){
                ++total;
                if(audit){
                    if(rejectNew&&(i>=visibleFace.size()||!visibleFace[i]))return SIZE_MAX;
                    visibleFace[i]=1;
                }
            }
        }
        return total;
    }
    void fitContact(){
        auto& h=thighShell;
        if(h.locks.empty())return;
        for(size_t i=0;i<h.samples.size();++i)h.points[i]=point(matrix(h.samples[i].w),h.samples[i].rest);
        for(size_t i=h.tree.size();i-->0;)h.refit(i);
        if(!contactPatch(false))return;
        // Only revisit unresolved folds from the first pass. Filter out
        // sewn faces and re-test visibility against the accepted skin.
        h.moved=posed;residualFaces.clear();
        for(auto k:check){
            auto t=faces[k];
            if(std::none_of(t.begin(),t.end(),[&](size_t i){return !boundary[i]&&mobility[i]>0;}))continue;
            if(h.hit(0,t,h.bounds(h.moved,t),14,1.f))residualFaces.push_back(t);
        }
        if(!residualFaces.empty())contactPatch(true);
    }
    // A true return means that contacts remain in the affected region.
    bool contactPatch(bool residual){
        auto& h=thighShell;
        if(residual){
            skirtShell.points=posed;
            for(size_t i=skirtShell.tree.size();i-->0;)skirtShell.refit(i);
        }
        else h.moved=posed;
        std::fill(h.shift.begin(),h.shift.end(),P{});
        patch.clear();check.clear();limitsToCheck.clear();ring.clear();
        for(const auto& t:(residual?residualFaces:h.locks))if(residual||h.hit(0,t,h.bounds(h.moved,t),0,1.f)){
            if(residual){
                bool found=false;
                if(!exposed(0,t,h.bounds(h.moved,t),found))continue;
            }
            if(ring.empty())ring.assign(cloth.size(),4);
            for(auto v:t)if(ring[v]&&(!residual||(!boundary[v]&&mobility[v]>0))){patch.push_back(v);ring[v]=0;}
        }
        if(patch.empty())return false;
        // Only the pierced triangles and two rings of mobile neighbours
        // may move. Include every incident edge and face in the audit.
        for(size_t j=0;j<patch.size();++j){
            auto i=patch[j];if(ring[i]>=2)continue;
            for(auto k:h.adjacent[i])for(auto v:faces[k])if(ring[v]==4&&!boundary[v]&&mobility[v]>0){
                ring[v]=ring[i]+1;patch.push_back(v);
            }
        }
        for(auto i:patch){
            for(auto k:h.adjacent[i]){
                auto [a,b,c]=faces[k];
                if((ring[a]!=4?a:ring[b]!=4?b:c)==i)check.push_back(k);
            }
            for(auto k:edgeNeighbours[i]){
                auto [a,b]=edges[k];
                if((ring[a]!=4?a:b)==i)limitsToCheck.push_back(k);
            }
        }
        auto& bound=edgeBound;
        for(auto k:limitsToCheck){
            auto [a,b]=edges[k];auto v=sub(h.moved[b],h.moved[a]);
            bound[k]=std::max(limits[k],std::sqrt(dot(v,v)));
        }
        trialLocal.resize(cloth.size());bestLocal.resize(cloth.size());
        size_t best=0;
        if(residual)crossed.assign(faces.size(),0);
        for(auto f:check)if(h.hit(0,faces[f],h.bounds(posed,faces[f]),14,1.f)){
            ++best;
            if(residual)crossed[f]=1;
        }
        const size_t initial=best;
        bool improved=false;
        // Start with the body normal. At a sharp crease retry from the
        // best pose against the fabric plane, then at half amplitude.
        for(int pass=0;pass<7;++pass){
            if(pass==3||pass==5){
                for(auto i:patch)h.moved[i]=improved?h.best[i]:posed[i];
                for(auto i:patch)h.shift[i]={};
                for(auto f:check)h.hit(0,faces[f],h.bounds(h.moved,faces[f]),pass==3?6:0,1.f);
            }
            // At a pinned hip, face normals alone can slide a pleat along
            // the skin. Transfer a bounded share of the nearest native
            // thigh's actual motion, keeping the side fixed in bind space.
            if(residual&&pass<3)for(auto i:patch){
                if(ring[i])continue;
                float closest=1.e9f;
                auto p=cloth[i].rest;
                for(auto& thigh:thighs){
                    auto vector=sub(p,thigh.hip);
                    float distance=dot(vector,vector);
                    if(distance>=closest)continue;
                    closest=distance;
                    auto d=sub(point(skin[thigh.bone],p),h.moved[i]);
                    float len=std::sqrt(dot(d,d));
                    if(len>.0001f)h.shift[i]=mul(d,std::min(.75f,.006f/len));
                }
            }
            for(auto i:patch){
                if(ring[i])continue;
                auto push=h.shift[i];auto mag=dot(push,push);
                if(!mag)continue;
                for(auto k:edgeNeighbours[i]){
                    auto [a,b]=edges[k];auto v=i==a?b:a;
                    if(ring[v]==4||ring[v]==0)continue;
                    if(dot(h.shift[v],h.shift[v])<.49f*mag)h.shift[v]=mul(push,.7f);
                }
            }
            for(auto i:patch){
                auto v=add(h.moved[i],mul(h.shift[i],(residual?1.f:std::min(1.f,2*mobility[i]))*(pass>=5?.5f:1.f)));
                auto d=sub(v,posed[i]);float d2=dot(d,d);
                h.moved[i]=d2>.012f*.012f?add(posed[i],mul(d,.012f/std::sqrt(d2))):v;
                h.shift[i]={};
            }
            for(int iter=0;iter<(residual?36:14);++iter){
                if(iter==0 || iter==4 || iter==8){
                    for(auto f:check){
                        auto [a,b,c]=faces[f];auto n=cross(sub(h.base[b],h.base[a]),sub(h.base[c],h.base[a]));
                        float area=dot(n,n);if(area<1.e-14f)continue;
                        auto u=sub(h.moved[b],h.moved[a]),v=sub(h.moved[c],h.moved[a]);
                        float error=.045f*area-dot(cross(u,v),n);if(error<=0)continue;
                        auto gb=cross(v,n),gc=cross(n,u),ga=mul(add(gb,gc),-1);
                        auto weight=[&](size_t k){return ring[k]==4?0.f:mobility[k];};
                        float wa=weight(a),wb=weight(b),wc=weight(c);
                        float denom=dot(ga,ga)*wa+dot(gb,gb)*wb+dot(gc,gc)*wc;
                        if(denom<1.e-24f)continue;
                        float step=error/denom;
                        h.moved[a]=add(h.moved[a],mul(ga,wa*step));
                        h.moved[b]=add(h.moved[b],mul(gb,wb*step));
                        h.moved[c]=add(h.moved[c],mul(gc,wc*step));
                    }
                    for(auto& [a,b,gap]:lining)if(ring[a]!=4&&ring[b]!=4){
                        float norm=dot(gap,gap);if(norm<1.e-15f)continue;
                        float h0=dot(sub(h.moved[a],h.moved[b]),gap);
                        if(h0<.05f*norm){
                            auto d=mul(gap,.5f*(.08f-h0/norm));
                            h.moved[a]=add(h.moved[a],d);h.moved[b]=sub(h.moved[b],d);
                        }
                    }
                }
                bool changed=false;
                for(auto k:limitsToCheck){
                    auto [a,b]=edges[k];auto d=sub(h.moved[b],h.moved[a]);float len=dot(d,d);
                    // Reserve a small strain margin for the residual solve.
                    float target=residual?bound[k]-.0001f:bound[k];
                    if(len<=(target+.000002f)*(target+.000002f))continue;
                    float wa=ring[a]==4?0:(residual?1.f:mobility[a]),wb=ring[b]==4?0:(residual?1.f:mobility[b]);
                    if(wa+wb<=0)continue;
                    len=std::sqrt(len);auto q=mul(d,1.15f*(len-target)/(len*(wa+wb)));
                    h.moved[a]=add(h.moved[a],mul(q,wa));h.moved[b]=sub(h.moved[b],mul(q,wb));changed=true;
                }
                if(!changed)break;
            }
            bool attainable=true;
            for(auto i:patch){
                auto extra=sub(h.moved[i],posed[i]);
                auto d=trialLocal[i]=add(offset[i],inverseVector(blend[i],extra));
                float cap=.32f*std::min(1.f,mobility[i]*3);
                if(!(dot(d,d)<=cap*cap&&dot(extra,extra)<=.013f*.013f))attainable=false;
                h.moved[i]=point(blend[i],add(cloth[i].rest,d));
            }
            size_t n=0;
            for(auto f:check)if(h.hit(0,faces[f],h.bounds(h.moved,faces[f]),pass>=3&&pass<5?6:0,1.f)){
                ++n;
                if(residual&&!crossed[f])attainable=false;
            }
            // Discard a trial if it trades contact for a flipped face,
            // separated lining or a new overstretched edge.
            if(attainable&&n<best&&(residual||n*6<=initial*5)){
                bool clean=true;
                for(auto f:check){
                    auto [a,b,c]=faces[f];auto normal=cross(sub(h.base[b],h.base[a]),sub(h.base[c],h.base[a]));
                    if(dot(normal,normal)<1.e-14f)continue;
                    if(dot(cross(sub(h.moved[b],h.moved[a]),sub(h.moved[c],h.moved[a])),normal)<=.005f*dot(normal,normal)){clean=false;break;}
                }
                for(auto& [a,b,gap]:lining)if(dot(sub(h.moved[a],h.moved[b]),gap)<=0)clean=false;
                for(auto k:limitsToCheck){
                    auto [a,b]=edges[k];auto d=sub(h.moved[b],h.moved[a]);
                    float cap=bound[k]<=limits[k]+.0001f?limits[k]+.00009f:bound[k]+(residual?0.f:.000004f);
                    if(dot(d,d)>cap*cap)clean=false;
                }
                if(clean){
                    improved=true;h.best=h.moved;best=n;
                    for(auto i:patch)bestLocal[i]=trialLocal[i];
                }
            }
            if(!best)break;
        }
        if(!improved)return true;
        // A moved fold may uncover a stationary seam elsewhere. Horizontal
        // visibility can only change in the swept height of affected faces.
        float low=1.e9f,high=-1.e9f;
        for(auto f:check)for(auto i:faces[f]){
            low=std::min({low,posed[i][1],h.best[i][1]});
            high=std::max({high,posed[i][1],h.best[i][1]});
        }
        // A retry must eliminate an exposed contact without exposing any
        // new face or increasing the total or visible intersection length.
        ContactAudit prev,next;
        auto before=exposedCount(posed,low,high,residual?&prev:nullptr);
        auto after=exposedCount(h.best,low,high,residual?&next:nullptr,residual);
        if(after>before||(residual&&(after==before||next.span>prev.span||next.total>prev.total)))return true;
        for(auto i:patch){
            if(dot(offset[i],offset[i])>0&&contacts)--contacts;
            offset[i]=bestLocal[i];posed[i]=h.best[i];
            auto length=std::sqrt(dot(offset[i],offset[i]));
            if(length>0){++contacts;peak=std::max(peak,length);}
        }
        return best!=0;
    }

    void prepare(const ExternalRig& rig,const RigPlan& plan){
        sourceContact=rig.profile=="PMX"&&plan.pmxSource;
        parts.resize(rig.parts.size());
        using Key=std::tuple<P,std::array<int,4>,std::array<float,4>>;
        std::map<Key,size_t> ids;
        std::set<std::pair<size_t,size_t>> links;
        for(size_t i=0;i<parts.size();++i){
            auto& src=rig.parts[i];auto& panel=parts[i];
            if(src.skin.size()!=src.vertices.size()||ExternalStrands::strand(src))continue;
            panel.count=src.vertices.size();
            std::vector<float> share(panel.count);
            std::vector<size_t> map(panel.count,SIZE_MAX);
            for(size_t j=0;j<panel.count;++j){
                auto& w=src.skin[j];
                for(int k=0;k<4;k++)if(w.weight[k]>0&&plan.targets.at(w.index[k]).find("Skirt")!=std::string::npos)
                    share[j]+=w.weight[k];
            }
            if(std::none_of(share.begin(),share.end(),[](float w){return w>0;}))continue;
            if(std::find(plan.targets.begin(),plan.targets.end(),"LeftUpLeg")!=plan.targets.end()){
                // A free return edge can carry only hip weights. Include it
                // only when it borders the skirt and every incident triangle
                // has a mobile corner, never pulling the connected leg mesh.
                std::map<P,std::pair<bool,bool>> border;
                for(size_t j=0;j+2<src.triangles.size();j+=3){
                    float most=0;
                    for(int k=0;k<3;k++)most=std::max(most,share.at(src.triangles[j+k]));
                    for(int k=0;k<3;k++){
                        auto a=src.triangles[j+k];
                        if(share[a]>0)continue;
                        auto& flags=border[src.vertices[a]];
                        flags.first|=most>.5f;flags.second|=most<.05f;
                    }
                }
                for(size_t j=0;j<panel.count;++j)if(!share[j]){
                    auto [touchesPanel,fixed]=border[src.vertices[j]];
                    if(!touchesPanel||fixed)continue;
                    const auto& w=src.skin[j];
                    for(int k=0;k<4;++k)if(w.weight[k]>.35f&&plan.targets.at(w.index[k])=="Hips")share[j]=.6f;
                }
            }
            auto node=[&](size_t j){
                if(map[j]!=SIZE_MAX)return map[j];
                const auto& w=src.skin[j];auto p=src.vertices[j];
                auto [it,fresh]=ids.emplace(Key{p,std::to_array(w.index),std::to_array(w.weight)},cloth.size());
                if(fresh){
                    cloth.push_back({p,w});mobility.push_back(share[j]);
                    for(int k=0;k<4;k++)if(w.weight[k]>0)used.insert(w.index[k]);
                }
                if(share[j]>0)panel.links.emplace_back(j,it->second);
                return map[j]=it->second;
            };
            for(size_t j=0;j+2<src.triangles.size();j+=3){
                bool active=false;
                for(int k=0;k<3;++k){
                    auto a=src.triangles[j+k],b=src.triangles[j+(k+1)%3];
                    if(share.at(a)+share.at(b)<.05f)continue;
                    auto x=node(a),y=node(b);
                    if(x!=y){links.emplace(std::minmax(x,y));active=true;}
                }
                if(active)faces.push_back({node(src.triangles[j]),node(src.triangles[j+1]),node(src.triangles[j+2])});
            }
        }
        edges.assign(links.begin(),links.end());
        if(edges.empty()){used.clear();return;}
        pairLining();
        auto pivot=[&](int i){auto& b=plan.bones.at(i).bind;return inverseVector(b,mul(col(b,12),-1));};
        for(std::string side:{"Left","Right"}){
            auto id=[&](std::string key){return int(std::find(plan.targets.begin(),plan.targets.end(),side+key)-plan.targets.begin());};
            int a=id("UpLeg"),b=id("Leg");
            if(a>=int(plan.targets.size())||b>=int(plan.targets.size()))continue;
            auto u=pivot(a),v=pivot(b),axis=sub(v,u);
            float len=dot(axis,axis);
            if(len<.01f)continue;
            std::vector<float> samples;
            for(auto& part:rig.parts)for(size_t j=0;j<part.skin.size();++j){
                auto& w=part.skin[j];
                float weight=0;
                for(int k=0;k<4;++k)if(w.index[k]==a)weight+=w.weight[k];
                if(weight<.7f)continue;
                auto d=sub(part.vertices.at(j),u);
                float t=dot(d,axis)/len;
                if(t<.05f||t>.58f)continue;
                d=sub(d,mul(axis,t));samples.push_back(std::sqrt(dot(d,d)));
            }
            if(samples.size()<12)continue;
            auto q=samples.begin()+samples.size()*4/5;
            std::nth_element(samples.begin(),q,samples.end());
            float radius=std::min(*q+.003f,.265f*std::sqrt(len));
            thighs.push_back({a,u,v,radius});used.insert(a);
        }
        for(auto [a,b]:edges){
            auto v=sub(cloth[a].rest,cloth[b].rest);
            limits.push_back(1.22f*std::sqrt(dot(v,v))+.002f);
        }
        prepareContact(rig,plan);
        skin.resize(plan.bones.size());handles.resize(skin.size());bind.resize(skin.size());
        blend.resize(cloth.size());offset.resize(cloth.size());posed.resize(cloth.size());
    }
    // Rest lengths, lining gaps and thigh radii are in model units.
    // Only remove a shared uniform scale. An individual bone's stretch
    // or a mixed palette must not rescale the rest of the garment.
    float panelScale()const{
        if(used.size()<2)return 1;
        const float scale=ExternalProportion::uniform(skin.at(*used.begin()));
        if(!(scale>=.24999f&&scale<=4.00001f)||std::abs(scale-1.f)<.00001f)return 1;
        for(int k:used)
            if(std::abs(ExternalProportion::uniform(skin.at(k))-scale)>.00001f*scale)return 1;
        return scale;
    }
    std::vector<M> modelSkin;
    void solve(){
        const float scale=panelScale();
        if(scale==1)return solvePanel();
        modelSkin.resize(skin.size());
        for(int k:used)modelSkin[k]=ExternalProportion::local(skin[k],scale);
        // Leave the exact input intact for the next frame's change check.
        struct Restore {
            std::vector<M>& raw;
            std::vector<M>& local;
            ~Restore(){raw.swap(local);}
        } restore{skin,modelSkin};
        skin.swap(modelSkin);
        solvePanel();
    }
    void solvePanel(){
        ++ticks;contacts=0;
        for(size_t i=0;i<cloth.size();++i){
            blend[i]=matrix(cloth[i].w);posed[i]=point(blend[i],cloth[i].rest);offset[i]={};
        }
        if(rigidRest())return;
        // Keep edge relaxation from pulling a panel through a lifted leg.
        // The outward side comes from the original animated surface.
        auto protect=[&]{
            for(auto& thigh:thighs){
                auto u=point(skin[thigh.bone],thigh.hip),v=point(skin[thigh.bone],thigh.knee);
                auto axis=sub(v,u);float len=dot(axis,axis);
                if(len<.01f)continue;
                for(size_t i=0;i<cloth.size();++i){
                    if(!mobility[i]||dot(offset[i],offset[i])<1.e-10f)continue;
                    auto p=sub(posed[i],u);
                    float t=dot(p,axis)/len;
                    if(t>.75f&&t<1.3f){
                        // A purely radial collision check lets the hem slide
                        // past a bent knee. Limit loss of axial coverage in
                        // the knee ring, fading smoothly toward the thigh.
                        auto radial=sub(p,mul(axis,t));
                        float cover=std::clamp((t-.84f)/.08f,0.f,1.f)*
                            std::clamp((1.18f-t)/.08f,0.f,1.f)*
                            std::clamp((2.f-std::sqrt(dot(radial,radial))/thigh.radius)/.5f,0.f,1.f);
                        float slide=dot(offset[i],axis)/len;
                        if(cover>0&&slide<-.012f){
                            offset[i]=sub(offset[i],mul(axis,(slide+.012f)*.18f*cover));++reach;
                        }
                        auto delta=sub(posed[i],v);
                        float distance=std::sqrt(dot(delta,delta));
                        if(distance>.001f){
                            auto direction=mul(delta,1/distance);
                            auto moved=add(delta,offset[i]);
                            if(dot(direction,moved)>.001f)direction=unit(moved);
                            float correction=std::min(thigh.radius*.76f,distance)-dot(direction,moved);
                            if(correction>0){offset[i]=add(offset[i],mul(direction,correction));++reach;}
                        }
                    }
                    if(t<0||t>1)continue;
                    auto normal=sub(p,mul(axis,t));
                    float r=std::sqrt(dot(normal,normal));
                    if(r<.001f)continue;
                    normal=mul(normal,1/r);
                    float radius=thigh.radius*(1-.35f*std::clamp((t-.38f)*1.7f,0.f,1.f));
                    auto now=add(p,offset[i]);
                    float along=dot(now,axis)/len;
                    if(along<0||along>1)continue;
                    auto off=sub(now,mul(axis,along));
                    float current=std::sqrt(dot(off,off));
                    if(current>.001f&&dot(normal,off)>0)normal=mul(off,1/current);
                    // The posed layer can already be inside the leg. Give
                    // paired fabric bounded clearance without inflating
                    // vertices already outside the fitted thigh.
                    float clearance=lining.empty()?0.f:.008f;
                    float push=std::min(radius,r+clearance)-dot(off,normal);
                    if(push>0){offset[i]=add(offset[i],mul(normal,push));++guarded;}
                }
            }
        };
        auto keepWinding=[&]{
            if(!orient(&mobility))return false;
            ++reoriented;
            return true;
        };
        for(size_t j=0;j<edges.size();++j){
            auto [a,b]=edges[j];auto v=sub(posed[b],posed[a]);
            float excess=std::sqrt(dot(v,v))-limits[j];
            stretched+=excess>.0001f;worst=std::max(worst,excess);
        }
        // Keep opposite layers registered after the strain solve. Use the
        // animated outer/inner basis so the source gap rotates with the fold.
        for(auto& pair:lining){
            auto [a,b,_]=pair;auto v=sub(cloth[a].rest,cloth[b].rest);
            auto transform=[&](const M& m){return add(add(mul(col(m,0),v[0]),mul(col(m,4),v[1])),mul(col(m,8),v[2]));};
            pair.gap=mul(add(transform(blend[a]),transform(blend[b])),.5f);
            splitBefore+=dot(sub(posed[a],posed[b]),pair.gap)<=0;
        }
        for(int pass=0;pass<32;++pass){
            bool changed=false;
            for(size_t j=0;j<edges.size();++j){
                size_t index=pass%2?edges.size()-1-j:j;
                auto [a,b]=edges[index];
                float limit=limits[index];
                auto v=sub(add(posed[b],offset[b]),add(posed[a],offset[a]));
                float length=std::sqrt(dot(v,v));
                if(length<=limit+.0001f)continue;
                // Pass strain along a connected pleat before the adjacent
                // edge undoes this projection. Finish with ordinary
                // projections so folds can settle against the leg guards.
                float relaxation=pass<24?1.45f:1.f;
                auto step=mul(v,relaxation*(length-limit)/(length*(mobility[a]+mobility[b])));
                offset[a]=add(offset[a],mul(step,mobility[a]));
                offset[b]=sub(offset[b],mul(step,mobility[b]));changed=true;
            }
            for(auto& [a,b,gap]:lining){
                auto delta=sub(sub(add(posed[a],offset[a]),add(posed[b],offset[b])),gap);
                if(dot(delta,delta)<1.e-9f)continue;
                offset[a]=sub(offset[a],mul(delta,.45f));offset[b]=add(offset[b],mul(delta,.45f));
                changed=true;
            }
            if(!changed)break;
            // Edges projected early in the sweep may be pulled apart again
            // by a neighbouring pleat. Revisit only severe residual strain,
            // then reapply thigh and knee contact and signed area.
            if(!lining.empty())for(size_t j=0;j<edges.size();++j){
                auto [a,b]=edges[j];
                auto v=sub(add(posed[b],offset[b]),add(posed[a],offset[a]));
                float length=std::sqrt(dot(v,v));
                float excess=length-limits[j]-.020f;
                if(excess<=0)continue;
                auto step=mul(v,std::min(.05f,1.15f*excess)/(length*(mobility[a]+mobility[b])));
                offset[a]=add(offset[a],mul(step,mobility[a]));
                offset[b]=sub(offset[b],mul(step,mobility[b]));
            }
            protect();
            keepWinding();
        }
        // Most poses exit on the first pass. Bound the worst case for
        // very narrow folds at a pinned hem.
        for(int i=0;i<192;++i)if(!keepWinding())break;
        // Correct the signed separation of paired layers after winding
        // projection. A thin lining can cross its outer face even when both
        // triangles still point the right way. Leave tangential slip intact.
        if(!lining.empty())for(int pass=0;pass<128;++pass){
            auto reversedFace=[&]{
                for(auto [a,b,c]:faces){
                    auto u=sub(posed[b],posed[a]),v=sub(posed[c],posed[a]),n=cross(u,v);
                    if(dot(n,n)<1.e-14f)continue;
                    if(dot(cross(add(u,sub(offset[b],offset[a])),add(v,sub(offset[c],offset[a]))),n)<=0){
                        return true;
                    }
                }
                return false;
            };
            // Only unresolved folds justify additional winding passes.
            // Check the sign every eight passes to stop as soon as stable.
            if(pass>=32&&pass%8==0&&!reversedFace())break;
            bool adjusted=false;
            std::vector<unsigned char> touched;
            for(const auto& [a,b,gap]:lining){
                float norm=dot(gap,gap);
                if(norm<1.e-15f)continue;
                float height=dot(sub(add(posed[a],offset[a]),add(posed[b],offset[b])),gap);
                if(height>=.04f*norm)continue;
                auto d=mul(gap,.5f*(.06f-height/norm));
                offset[a]=add(offset[a],d);
                offset[b]=sub(offset[b],d);
                if(pass==0){
                    if(!adjusted)touched.assign(cloth.size(),0);
                    touched[a]=touched[b]=1;
                }
                adjusted=true;
            }
            // Revisit stretched edges once, then finish with the sign
            // constraints so tension cannot undo the restored separation.
            if(pass==0&&adjusted)for(size_t j=0;j<edges.size();++j){
                auto [a,b]=edges[j];
                if(!touched[a]&&!touched[b])continue;
                auto v=sub(add(posed[b],offset[b]),add(posed[a],offset[a]));
                float len=std::sqrt(dot(v,v)),mass=mobility[a]+mobility[b];
                if(len<=limits[j]+.0001f||mass<=0)continue;
                auto d=mul(v,(len-limits[j])/(len*mass));
                offset[a]=add(offset[a],mul(d,mobility[a]));
                offset[b]=sub(offset[b],mul(d,mobility[b]));
            }
            if(pass==0&&!adjusted&&!reversedFace())break;
            if(!keepWinding()&&!adjusted)break;
        }
        if(!thighShell.locks.empty())thighShell.base=posed;
        for(size_t i=0;i<cloth.size();++i){
            auto d=inverseVector(blend[i],offset[i]);float length=std::sqrt(dot(d,d));
            if(!std::isfinite(length)){offset[i]={};continue;}
            float bound=.32f*std::min(1.f,mobility[i]*3);
            if(length>bound){d=mul(d,bound/length);++limited;}
            offset[i]=d;posed[i]=point(blend[i],add(cloth[i].rest,d));
            if(length>0){++contacts;peak=std::max(peak,std::min(bound,length));}
        }
        fitContact();
        for(size_t j=0;j<edges.size();++j){
            auto [a,b]=edges[j];auto v=sub(posed[b],posed[a]);
            float excess=std::sqrt(dot(v,v))-limits[j];
            remaining+=excess>.0001f;result=std::max(result,excess);
        }
        for(auto& [a,b,gap]:lining)splitAfter+=dot(sub(posed[a],posed[b]),gap)<=0;
        // Audit the actual re-skinned surface after inverse-skin clamping.
        // Contact fitting already saved this pose before applying the offsets.
        auto original=[&](size_t i){
            return thighShell.locks.empty()?point(blend[i],cloth[i].rest):thighShell.base[i];
        };
        for(auto [a,b,c]:faces){
            auto p=original(a);
            auto n=cross(sub(original(b),p),sub(original(c),p));
            if(dot(n,n)<1.e-14f)continue;
            ++checked;
            auto m=cross(sub(posed[b],posed[a]),sub(posed[c],posed[a]));
            flipped+=dot(n,m)<=0;
        }
    }
};
}
