#pragma once
#include "ExternalFbx.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>

namespace GakuActors::NeckFit {
using P=RigPoint;
using UV=std::array<float,2>;
using Key=std::array<int,3>;
using Data=nlohmann::json;
inline P sub(P a,P b){for(int i=0;i<3;i++)a[i]-=b[i];return a;}
inline P add(P a,P b){for(int i=0;i<3;i++)a[i]+=b[i];return a;}
inline P mul(P a,float k){for(auto& c:a)c*=k;return a;}
inline P mix(P a,P b,float t){return add(mul(a,1-t),mul(b,t));}
inline P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline float dot(P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
inline float len(P a){return std::sqrt(dot(a,a));}
inline P unit(P a){return mul(a,1/std::max(len(a),1.e-9f));}
inline Key key(P p){
    Key k{};
    for(int i=0;i<3;i++){
        if(!(std::abs(p[i])<100))throw std::runtime_error("Invalid neck geometry");
        k[i]=int(std::round(p[i]*20000));
    }
    return k;
}
inline P pivot(const RigMatrix& m){
    P a{m[0],m[4],m[8]},b{m[1],m[5],m[9]},c{m[2],m[6],m[10]};
    float d=dot(a,cross(b,c));
    if(!(std::abs(d)>1.e-8f))throw std::runtime_error("Invalid head bind");
    return mul(add(add(mul(cross(b,c),m[12]),mul(cross(c,a),m[13])),mul(cross(a,b),m[14])),-1/d);
}
struct Point{P pos{},normal{},color{};};
using Ring=std::vector<Point>;
inline bool order(Ring& ring,P origin){
    if(ring.size()<8||ring.size()>96)return false;
    float area=0;
    P lo{1,1,1},hi{-1,-1,-1};
    for(size_t i=0;i<ring.size();++i){
        P a=sub(ring[i].pos,origin),b=sub(ring[(i+1)%ring.size()].pos,origin);
        float d=len(sub(a,b));
        if(!(d>.00005f&&d<.045f))return false;
        for(int k=0;k<3;k++){
            if(!(std::abs(a[k])<.081f))return false;
            lo[k]=std::min(lo[k],a[k]);hi[k]=std::max(hi[k],a[k]);
        }
        area+=a[0]*b[2]-a[2]*b[0];
    }
    if(!(lo[0]<-.012f&&hi[0]>.012f&&lo[2]<-.009f&&hi[2]>.009f&&
         lo[1]>-.06f&&hi[1]<.028f&&std::abs(area)>.001f&&std::abs(lo[0]+hi[0])<.012f))return false;
    if(area<0)std::reverse(ring.begin(),ring.end());
    // Establish correspondence at the middle of the throat, then follow
    // edge connectivity rather than sorting vertices by angle.
    auto front=std::max_element(ring.begin(),ring.end(),[](auto& a,auto& b){return a.pos[2]<b.pos[2];});
    std::rotate(ring.begin(),front,ring.end());
    return true;
}
inline Ring profile(const Data& rows,P origin,float scale=1){
    Ring r;
    if(!rows.is_array()||rows.size()>96||!(scale>=.5f&&scale<=1.5f))return {};
    for(auto& row:rows){
        if(!row.is_array()||row.size()!=9)return {};
        Point v;
        for(int i=0;i<3;i++){
            v.pos[i]=origin[i]+scale*row[i].get<float>();
            v.normal[i]=row[i+3].get<float>();
            v.color[i]=row[i+6].get<float>();
            if(!(v.color[i]>=0&&v.color[i]<=255))return {};
        }
        if(!(std::abs(len(v.normal)-1)<.1f))return {};
        r.push_back(v);
    }
    if(!order(r,origin))return {};
    return r;
}
inline Data read(const std::filesystem::path& file){
    std::error_code e;
    if(std::filesystem::file_size(file,e)>65536||e)return {};
    return Data::parse(std::ifstream(file),nullptr,false);
}
inline Ring boundary(const ExternalPart& p,P origin,const RigPlan* plan){
    using Edge=std::pair<Key,Key>;
    std::map<Edge,int> counts;
    std::map<Key,int> indices;
    if(p.triangles.size()%3||p.normals.size()!=p.vertices.size())return {};
    for(size_t j=0;j<p.triangles.size();j+=3)for(int k=0;k<3;k++){
        int i=p.triangles[j+k],other=p.triangles[j+(k+1)%3];
        auto a=p.vertices.at(i),b=p.vertices.at(other);
        if(len(sub(a,origin))>.105f||len(sub(b,origin))>.105f)continue;
        auto u=key(a),v=key(b);if(u==v)continue;
        indices[u]=i;indices[v]=other;
        counts[std::minmax(u,v)]++;
    }
    std::map<Key,std::vector<Key>> adj;
    for(auto& [edge,n]:counts)if(n==1){
        auto& [a,b]=edge;adj[a].push_back(b);adj[b].push_back(a);
    }
    std::set<Key> visited;
    Ring result;
    for(auto& [start,edges]:adj){
        if(visited.contains(start)||edges.size()!=2)continue;
        Key prev=start,at=start;
        Ring r;bool closed=false;
        while(visited.insert(at).second&&r.size()<96){
            auto& pair=adj.at(at);
            if(pair.size()!=2)break;
            int i=indices.at(at);
            if(plan){
                auto& w=p.skin.at(i);
                float total=0;
                for(int l=0;l<4;++l)if(w.weight[l]>0){
                    auto& name=plan->targets.at(w.index[l]);
                    if(name=="Head"||name=="Neck")total+=w.weight[l];
                }
                if(total<.56f)break;
            }
            r.push_back({p.vertices[i],p.normals[i]});
            Key next=pair[0]==prev?pair[1]:pair[0]; prev=at;at=next;
            if(at==start){closed=true;break;}
        }
        if(!closed||!order(r,origin))continue;
        if(!result.empty())return {};
        result=std::move(r);
    }
    return result;
}
inline std::vector<float> knots(const Ring& r){
    std::vector<float> u{0};
    for(size_t i=0;i<r.size();i++)u.push_back(u.back()+len(sub(r[i].pos,r[(i+1)%r.size()].pos)));
    for(float& x:u)x/=u.back();
    return u;
}
inline Point at(const Ring& r,const std::vector<float>& u,float t){
    size_t i=std::min(r.size()-1,size_t(std::upper_bound(u.begin(),u.end(),t)-u.begin()-1));
    float f=(t-u[i])/(u[i+1]-u[i]);
    auto& a=r[i];auto& b=r[(i+1)%r.size()];
    return {mix(a.pos,b.pos,f),unit(mix(a.normal,b.normal,f)),mix(a.color,b.color,f)};
}
inline float distance(P p,const Ring& r){
    float d=1;
    for(size_t i=0;i<r.size();i++){
        auto a=r[i].pos,e=sub(r[(i+1)%r.size()].pos,a),v=sub(p,a);
        d=std::min(d,len(sub(v,mul(e,std::clamp(dot(e,v)/dot(e,e),0.f,1.f)))));
    }
    return d;
}
inline float separation(const Ring& a,const Ring& b){
    float d=0;
    for(auto& v:a)d=std::max(d,distance(v.pos,b));
    for(auto& v:b)d=std::max(d,distance(v.pos,a));
    return d;
}
struct Blend {UV uv;float strength;};
struct Result {
    std::string status="unavailable";
    std::filesystem::path texture;
    std::vector<Blend> mask;
    P color{};
    float before{},after{};
    int added{},trimmed{},moved{},samples{};
    Ring fitted;
    bool applied()const{return status=="joined";}
    Data report()const{
        Data result={{"status",status},{"beforeMm",before*1000},{"afterMm",after*1000},
                     {"trimmedTriangles",applied()?trimmed:0},{"addedTriangles",applied()?added:0},{"adjustedCorners",applied()?moved:0},{"checkedPoses",samples}};
        return result;
    }
};
inline RigWeight towardHead(const RigWeight& w,int head,float t){
    if(t>=.99999f){RigWeight h{};h.index[0]=head;h.weight[0]=1;return h;}
    std::map<int,float> total;
    for(int i=0;i<4;i++)if(w.weight[i]>0)total[w.index[i]]+=w.weight[i]*(1-t);
    total[head]+=t;
    std::vector<std::pair<float,int>> by;
    for(auto [i,v]:total)by.emplace_back(v,i);
    std::sort(by.rbegin(),by.rend());by.resize(4);
    float sum=0;for(auto [v,i]:by)sum+=v;
    RigWeight out{};
    for(int k=0;k<4;k++){out.index[k]=by[k].second;out.weight[k]=by[k].first/sum;}
    return out;
}
// Some donors include the underside of the jaw in a second skin band.
// Peel only a connected strip between a flared opening and a neck ring.
// All of its corners must be driven primarily by Head/Neck. Never edit the source.
inline bool trimFlare(ExternalPart& p,P center,const RigPlan& plan){
    if(!p.pmxEyes.empty()||!p.shoulderContact.empty()||
       p.vertices.size()!=p.triangles.size()||p.triangles.size()%3||
       p.normals.size()!=p.vertices.size())return false;
    for(auto& m:p.morphs)if(m.delta.size()!=p.vertices.size())return false;
    std::map<Key,std::vector<size_t>> incident;
    std::map<std::pair<Key,Key>,int> edges,all;
    for(size_t j=0;j<p.vertices.size();j+=3)for(int k=0;k<3;k++){
        auto a=p.vertices[j+k],b=p.vertices[j+(k+1)%3];
        if(len(sub(a,center))<=.106f&&len(sub(b,center))<=.106f)all[std::minmax(key(a),key(b))]++;
    }
    for(size_t j=0;j<p.vertices.size();j+=3){
        bool owned=true;
        for(int k=0;k<3;k++){
            auto i=j+k;
            if(p.triangles[i]<0||size_t(p.triangles[i])/3!=j/3)return false;
            auto x=sub(p.vertices[i],center);
            if(len(x)>.106f||x[1]<-.045f||x[1]>.065f){owned=false;break;}
            auto& w=p.skin[i];float f=0;
            for(int t=0;t<4;t++)if(w.weight[t]>0){
                auto& name=plan.targets.at(w.index[t]);
                if(name=="Head"||name=="Neck")f+=w.weight[t];
            }
            if(f<.95f){owned=false;break;}
        }
        if(!owned)continue;
        for(int k=0;k<3;k++){
            auto a=key(p.vertices[j+k]),b=key(p.vertices[j+(k+1)%3]);
            incident[a].push_back(j);edges[std::minmax(a,b)]++;
        }
    }
    std::map<Key,std::vector<Key>> adj;
    for(auto& [edge,n]:edges)if(n==1){
        auto [a,b]=edge;adj[a].push_back(b);adj[b].push_back(a);
    }
    std::set<size_t> strip;
    for(auto& [a,ids]:incident){
        auto x=sub(mul(P{float(a[0]),float(a[1]),float(a[2])},.00005f),center);
        if(x[1]>.028f&&std::abs(x[0])>.05f&&adj.count(a))strip.insert(ids.front());
    }
    if(strip.empty())return false;
    std::vector<size_t> queue(strip.begin(),strip.end());
    for(size_t i=0;i<queue.size();i++)for(int k=0;k<3;k++)
        for(auto j:incident.at(key(p.vertices[queue[i]+k])))if(strip.insert(j).second)queue.push_back(j);
    if(strip.size()<16||strip.size()>192)return false;
    std::set<Key> seen;
    int lips=0,roots=0;
    for(auto& [start,n]:adj){
        if(seen.contains(start)||!strip.count(incident.at(start).front()))continue;
        Key prev=start,cur=start;
        bool free=true,attached=true;
        Ring loop;float lo=1,hi=-1;
        do{
            if(!seen.insert(cur).second||adj[cur].size()!=2||loop.size()>=96)return false;
            auto x=mul(P{float(cur[0]),float(cur[1]),float(cur[2])},.00005f);
            lo=std::min(lo,x[0]-center[0]);hi=std::max(hi,x[0]-center[0]);
            loop.push_back({x});
            auto next=adj[cur][0]==prev?adj[cur][1]:adj[cur][0];
            int n=all.at(std::minmax(cur,next));
            free&=n==1;attached&=n==2;
            prev=cur;cur=next;
        }while(cur!=start);
        if(attached&&order(loop,center))roots++;
        else if(free&&lo<-.05f&&hi>.05f&&std::abs(lo+hi)<.012f)lips++;
        else return false;
    }
    if(roots!=1||lips!=1)return false;
    size_t write=0;
    for(size_t j=0;j<p.vertices.size();j+=3)if(!strip.count(j)){
        for(int k=0;k<3;k++){
            auto i=j+k;
            p.vertices[write]=p.vertices[i];p.normals[write]=p.normals[i];
            for(auto& m:p.morphs)m.delta[write]=m.delta[i];
            p.uv[write]=p.uv[i];p.skin[write]=p.skin[i];
            p.triangles[write]=int(write)+p.triangles[i]-int(i);++write;
        }
    }
    for(auto& m:p.morphs)m.delta.resize(write);
    p.vertices.resize(write);p.normals.resize(write);p.uv.resize(write);
    p.skin.resize(write);p.triangles.resize(write);
    return true;
}
inline Result attempt(ExternalRig& rig,RigPlan& plan,const TargetRig& target,const Ring& face,float reach,bool trim){
    Result res;
    if(face.empty()||!target.count("Head"))return res;
    P center=pivot(target.at("Head").bind);
    auto h=std::find(plan.targets.begin(),plan.targets.end(),"Head");
    if(h==plan.targets.end())return res;
    int head=int(h-plan.targets.begin());
    ExternalPart* selected=nullptr;ExternalPart cut;
    Ring rim;
    for(auto& p:rig.parts){
        auto label=p.meshName;for(char& c:label)c=char(std::tolower((unsigned char)c));
        if(!(label.starts_with("bodyskin")||label=="body"||label=="m_body")||
            p.attachment!=ExternalPart::Attachment::None||p.skin.size()!=p.vertices.size()||
            p.uv.size()!=p.vertices.size())continue;
        auto ring=boundary(p,center,&plan);
        if(trim&&ring.empty()&&p.shoulderContact.empty()&&p.pmxEyes.empty()){
            ExternalPart test=p;
            if(trimFlare(test,center,plan)){
                ring=boundary(test,center,&plan);
                if(!ring.empty())cut=std::move(test);
            }
        }
        if(ring.empty())continue;
        if(selected){res.status="ambiguous";return res;}
        selected=&p;rim=std::move(ring);
    }
    if(!selected)return res;
    auto& p=cut.vertices.empty()?*selected:cut;
    res.trimmed=int((selected->vertices.size()-p.vertices.size())/3);
    res.before=res.after=separation(face,rim);
    if(res.before<=.0002f){res.status="intact";return res;}
    res.status="unsafe";
    if(res.before>.035f||p.triangles.size()!=p.vertices.size())return res;
    for(size_t i=0;i<p.triangles.size();i++)if(p.triangles[i]<0||size_t(p.triangles[i])/3!=i/3)return res;
    for(auto& m:p.morphs)if(m.delta.size()!=p.vertices.size())return res;
    auto u=knots(rim),v=knots(face);
    std::map<Key,size_t> boundaryIndex;
    for(size_t i=0;i<rim.size();i++)boundaryIndex[key(rim[i].pos)]=i;
    // Snap close parameters, so the union of knots never creates slivers.
    for(size_t i=1;i<rim.size();++i)for(size_t j=1;j<face.size();++j)
        if(std::abs(u[i]-v[j])<.004f&&v[j]>u[i-1]+.004f&&v[j]<u[i+1]-.004f)u[i]=v[j];
    for(size_t i=0;i<rim.size();i++)
        if(len(sub(at(face,v,u[i]).pos,rim[i].pos))>.044f)return res;
    // Copy on success. Only vertices connected to a proven neck rim are
    // eligible. Nearby collars, ribbons and independent layers stay intact.
    std::map<Key,std::set<Key>> links;
    for(size_t j=0;j<p.vertices.size();j+=3)for(size_t k=0;k<3;k++){
        auto a=p.vertices[j+k],b=p.vertices[j+(k+1)%3];
        if(len(sub(a,center))>.094f||len(sub(b,center))>.094f)continue;
        links[key(a)].insert(key(b));links[key(b)].insert(key(a));
    }
    std::set<Key> connected;
    std::vector<Key> queue;
    for(auto& [k,i]:boundaryIndex){queue.push_back(k);connected.insert(k);}
    for(size_t i=0;i<queue.size();i++)for(auto next:links[queue[i]])
        if(connected.insert(next).second)queue.push_back(next);
    struct V{P pos,n;UV uv;RigWeight skin;float f;size_t src;};
    std::vector<V> verts;verts.reserve(p.vertices.size());
    for(size_t j=0;j<p.vertices.size();j++){
        size_t idx=p.triangles[j];auto x=p.vertices[idx];V q{x,p.normals[idx],p.uv[idx],p.skin[idx],0,idx};
        auto k=key(x);
        if(connected.contains(k)){
            auto edge=boundaryIndex.find(k);
            float s=0,d=1;
            P delta{},normal{};
            if(edge!=boundaryIndex.end()){
                auto goal=at(face,v,u[edge->second]);
                q.pos=goal.pos;q.n=goal.normal;q.f=1;
            }else{
                for(size_t i=0;i<rim.size();i++){
                    float dist=len(sub(x,rim[i].pos));
                    d=std::min(d,dist);
                    float a=1.f/(.00001f+dist*dist);a*=a;
                    auto goal=at(face,v,u[i]);
                    delta=add(delta,mul(sub(goal.pos,rim[i].pos),a));normal=add(normal,mul(goal.normal,a));s+=a;
                }
                float t=std::clamp(1-d/reach,0.f,1.f);
                q.f=t*t*(3-2*t);
                q.pos=add(x,mul(delta,q.f/s));
                if(q.f>0)q.n=unit(mix(q.n,unit(normal),q.f*.65f));
            }
            if(q.f>0){q.skin=towardHead(q.skin,head,q.f);res.moved++;}
        }
        verts.push_back(q);
    }
    ExternalPart out=p;
    size_t dest=0;
    std::vector<size_t> affected;
    auto append=[&](const V& a,const V& b,const V& c){
        if(a.f+b.f+c.f<=0)return;
        affected.push_back(dest);
        for(auto item:{a,b,c}){
            bool extra=dest>=p.vertices.size();
            size_t i=extra?dest:size_t(p.triangles[dest]);
            if(extra){
                out.triangles.push_back(int(i));
                out.vertices.push_back(item.pos);out.normals.push_back(item.n);
                out.uv.push_back(item.uv);out.skin.push_back(item.skin);
            }else{
                out.vertices[i]=item.pos;out.normals[i]=item.n;
                out.uv[i]=item.uv;out.skin[i]=item.skin;
            }
            out.shoulderContact.erase(i);
            if(auto contact=p.shoulderContact.find(item.src);contact!=p.shoulderContact.end())
                out.shoulderContact.emplace(i,contact->second);
            for(size_t j=0;j<p.morphs.size();j++){
                auto delta=mul(p.morphs[j].delta[item.src],1-item.f);
                if(extra)out.morphs[j].delta.push_back(delta);
                else out.morphs[j].delta[i]=delta;
            }
            ++dest;
            if(a.f+b.f+c.f>0)res.mask.push_back({item.uv,item.f});
        }
        dest=out.vertices.size();
    };
    for(size_t j=0;j<verts.size();j+=3){
        dest=j;
        bool done=false;
        for(int k=0;k<3&&!done;++k){
            auto& a=verts[j+k];auto& b=verts[j+(k+1)%3];auto& c=verts[j+(k+2)%3];
            if(a.f!=1||b.f!=1)continue;
            auto l=boundaryIndex.find(key(p.vertices[a.src])),r=boundaryIndex.find(key(p.vertices[b.src]));
            if(l==boundaryIndex.end()||r==boundaryIndex.end())continue;
            auto i=l->second,t=r->second;
            bool reverse=(t+1)%rim.size()==i;
            if(!reverse&&(i+1)%rim.size()!=t)continue;
            if(reverse)std::swap(i,t);
            V prev=a;
            for(size_t q=1;q<face.size();q++){
                size_t m=reverse?face.size()-q:q;
                if(v[m]<=u[i]||v[m]>=u[i+1])continue;
                float f=(v[m]-u[i])/(u[i+1]-u[i]);if(reverse)f=1-f;
                V z=a;z.pos=face[m].pos;z.n=face[m].normal;
                for(int b0=0;b0<2;b0++)z.uv[b0]=std::lerp(a.uv[b0],b.uv[b0],f);
                append(prev,z,c);prev=z;res.added++;
            }
            append(prev,b,c);done=true;
        }
        if(!done)append(verts[j],verts[j+1],verts[j+2]);
    }
    // Compare orientation with the donor before committing the edit.
    for(auto j:affected)if(j<p.triangles.size()){
        auto normal=[&](const ExternalPart& part){
            auto a=part.vertices[part.triangles[j]],b=part.vertices[part.triangles[j+1]],c=part.vertices[part.triangles[j+2]];
            return cross(sub(b,a),sub(c,a));
        };
        if(dot(normal(p),normal(out))<=0)return res;
    }
    auto check=boundary(out,center,&plan);
    if(check.empty()||separation(check,face)>.00005f)return res;
    // Simulate head motion relative to the neck. Every rim point must
    // remain on the native opening, and the blend must not collapse.
    for(auto angle:std::array<P,7>{{{0,0,0},{.35f,0,0},{-.35f,0,0},{0,.65f,0},{0,-.65f,0},{0,0,.3f},{0,0,-.3f}}}){
        auto pose=[&](P x,float factor){
            P y=sub(x,center);
            for(int i=0;i<3;i++){
                int b=(i+1)%3,c=(i+2)%3;float ca=std::cos(angle[i]),sa=std::sin(angle[i]);
                float t=y[b]*ca-y[c]*sa;y[c]=y[b]*sa+y[c]*ca;y[b]=t;
            }
            return mix(x,add(center,y),factor);
        };
        auto dest=face;for(auto& point:dest)point.pos=pose(point.pos,1);
        for(auto j:affected){
            P tri[3];
            for(int k=0;k<3;k++){
                size_t idx=out.triangles[j+k];auto& w=out.skin[idx];float f=0;
                for(int b=0;b<4;b++)if(w.index[b]==head)f+=w.weight[b];
                auto x=out.vertices[idx];tri[k]=pose(x,f);
                if(distance(x,check)<1.e-6f&&distance(tri[k],dest)>.00005f)return res;
            }
            float area=len(cross(sub(tri[1],tri[0]),sub(tri[2],tri[0])));
            if(!std::isfinite(area)||area<1.e-10f)return res;
        }
        res.samples++;
    }
    res.after=separation(check,face);
    res.fitted=std::move(check);
    res.texture=p.texture;res.status="joined";
    for(auto& point:face)res.color=add(res.color,mul(point.color,1.f/face.size()));
    plan.vertices=plan.vertices-selected->vertices.size()+out.vertices.size();*selected=std::move(out);
    return res;
}
inline Result join(ExternalRig& rig,RigPlan& plan,const TargetRig& target,const Ring& face){
    if(face.empty()||!target.count("Head"))return {};
    auto r=attempt(rig,plan,target,face,.039f,false);
    bool trim=r.status=="unavailable";
    if(!trim&&r.status!="unsafe")return r;
    // Confine the transition when a short collar would otherwise flip.
    // Retry only on private copies with all original validation enabled.
    for(float reach:{.012f,.001f,.055f}){
        r=attempt(rig,plan,target,face,reach,trim);
        if(r.status!="unsafe")break;
    }
    return r;
}
// The live texture is bottom-up RGBA; GDI+ supplies top-down BGRA.
// Blend only the skin pixels covered by the fitted UV triangles.
inline size_t tint(const Result& fit,unsigned char* pixels,int w,int h,bool bgra){
    if(!fit.applied()||fit.color[0]<110||!pixels||w<1||h<1||w>4096||h>4096)return 0;
    std::vector<unsigned char> blend(size_t(w)*h);
    int budget=4000000;
    for(size_t i=0;i<fit.mask.size();i+=3){
        P t[3];
        for(int j=0;j<3;j++){
            auto& a=fit.mask[i+j];
            if(!(a.uv[0]>=0&&a.uv[0]<=1&&a.uv[1]>=0&&a.uv[1]<=1))return 0;
            t[j]={a.uv[0]*w-.5f,(bgra?1-a.uv[1]:a.uv[1])*h-.5f,a.strength};
        }
        auto a=t[0],b=sub(t[1],a),c=sub(t[2],a);
        float det=b[0]*c[1]-b[1]*c[0];if(std::abs(det)<1.e-6f)continue;
        for(int y=std::max(0,int(std::min({a[1],t[1][1],t[2][1]})));y<h&&y<=std::max({a[1],t[1][1],t[2][1]});y++)
        for(int x=std::max(0,int(std::min({a[0],t[1][0],t[2][0]})));x<w&&x<=std::max({a[0],t[1][0],t[2][0]});x++){
            if(--budget<0)return 0;
            float s=((x-a[0])*c[1]-(y-a[1])*c[0])/det,r=(b[0]*(y-a[1])-b[1]*(x-a[0]))/det;
            if(s<0||r<0||s+r>1)continue;
            auto& k=blend[y*w+x];k=std::max(k,static_cast<unsigned char>(255*std::clamp(a[2]+s*b[2]+r*c[2],0.f,1.f)));
        }
    }
    P mean{};float total=0;
    for(size_t i=0;i<blend.size();i++)if(blend[i]){
        auto p=pixels+4*i;
        int red=p[bgra?2:0],blue=p[bgra?0:2];
        if(red<100||blue<60||p[1]<70||red+12<p[1]||red+12<blue){blend[i]=0;continue;}
        if(blend[i]>180){mean=add(mean,P{float(red),float(p[1]),float(blue)});++total;}
    }
    if(total<4)return 0;
    auto delta=sub(fit.color,mul(mean,1/total));
    size_t count=0;
    for(size_t i=0;i<blend.size();i++)if(blend[i]){
        for(int j=0;j<3;j++){
            auto& q=pixels[4*i+(bgra?2-j:j)];
            q=static_cast<unsigned char>(std::clamp(q+std::clamp(delta[j],-24.f,24.f)*blend[i]/255+.5f,0.f,255.f));
        }
        count++;
    }
    return count;
}
}
