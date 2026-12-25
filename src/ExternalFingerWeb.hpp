#pragma once
#include "ExternalFbx.hpp"
#include <algorithm>
#include <cmath>

namespace GakuActors::FingerFit {
// A short web can appear well joined in a fist but tear when just one
// finger extends. Test the MCP joints together in the lateral bind pose.
// Only transfer existing mass between adjacent roots on the same hand.
using WebMoves=std::map<RigWeight*,std::pair<int,float>>;
// The same MCP blend can drive a sub-millimetre seam or a long strip
// reaching the next joint. Measure incident edges in bind space before
// adjusting the residual palm / PIP influences left by the web solve.
inline void conditionCreases(ExternalRig& rig,const std::map<int,int>& digit,
                             const int (&root)[4],const int (&hinge)[4],int palm,
                             const RigPoint (&pivot)[4],float sign){
    using Corner=std::pair<RigPoint,int>;
    struct Fan {
        float longest{},across[4]{1,1,1,1};
        std::set<RigWeight*> corners;
        std::set<Corner> neighbors;
    };
    std::map<Corner,Fan> fans;
    for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None){
        if(std::none_of(part.skin.begin(),part.skin.end(),
                        [&](const auto& w){return digit.count(w.index[0]);}))continue;
        for(size_t j=2;j<part.triangles.size();j+=3){
            int d[3];
            bool hand=true;
            for(int k=0;k<3;++k){
                auto it=digit.find(part.skin.at(part.triangles[j-2+k]).index[0]);
                if(it==digit.end()){hand=false;break;}
                d[k]=it->second;
            }
            if(!hand)continue;
            for(int k=0;k<3;++k){
                auto i=part.triangles[j-2+k];
                auto& w=part.skin.at(i);
                if(w.index[0]!=root[d[k]])continue;
                const auto& p=part.vertices.at(i);
                auto& fan=fans[{p,d[k]}];
                fan.corners.insert(&w);
                for(int l=0;l<3;++l)if(l!=k){
                    auto other=part.triangles[j-2+l];
                    const auto& q=part.vertices.at(other);
                    float len=0;
                    for(int c=0;c<3;++c)len+=(q[c]-p[c])*(q[c]-p[c]);
                    len=std::sqrt(len);
                    fan.longest=std::max(fan.longest,len);
                    if(std::abs(d[k]-d[l])<=1&&part.skin[other].index[0]==root[d[l]]){
                        if(d[k]!=d[l])fan.across[d[l]]=std::min(fan.across[d[l]],len);
                        fan.neighbors.emplace(q,d[l]);
                    }
                }
            }
        }
    }
    std::set<std::pair<Corner,int>> opposite,along;
    for(auto& [key,fan]:fans){
        const auto& [p,d]=key;
        float x=sign*(p[0]-pivot[d][0]),y=p[1]-pivot[d][1];
        for(auto* w:fan.corners){
            int other=-1,bend=-1,anchor=-1;
            bool valid=true;
            for(int k=1;k<4;++k)if(w->weight[k]>0){
                int id=w->index[k];
                auto it=digit.find(id);
                if(id==palm&&anchor<0)anchor=k;
                else if(id==hinge[d]&&bend<0)bend=k;
                else if(it!=digit.end()&&std::abs(it->second-d)==1&&id==root[it->second]&&other<0)other=k;
                else valid=false;
            }
            if(!valid||bend<0)continue;
            auto& a=w->weight[0];
            auto& b=w->weight[bend];
            float support=anchor<0?0.f:w->weight[anchor];
            if(other>=0){
                auto& adjacent=w->weight[other];
                float across=fan.across[digit.at(w->index[other])];
                if(across<.0015f&&adjacent>.32f&&b<.10f){
                    // Leave a little PIP travel so the web can follow
                    // the bend without separating around two hinge axes.
                    float excess=std::max(0.f,adjacent-.45f);
                    float seam=std::min(1.f,(.0015f-across)/.0009f);
                    float shift=b*.95f*seam;
                    a+=shift+excess;adjacent-=excess;b-=shift;
                    for(const auto& neighbor:fan.neighbors){
                        if(root[neighbor.second]==w->index[other])opposite.emplace(neighbor,d);
                        if(neighbor.second==d&&shift>.01f)
                            along.emplace(neighbor,digit.at(w->index[other]));
                    }
                }else if(across<.006f&&fan.longest>.016f&&x>.003f&&x<.010f&&support>.07f){
                    // Keep a quarter of the palm anchor. Do not change
                    // the ratio between the two supporting knuckles.
                    float shift=.75f*support;
                    float share=shift*a/(a+adjacent);
                    a+=share;adjacent+=shift-share;w->weight[anchor]-=shift;
                }
            }else if(support<.01f&&b>.10f&&a-b>.02f){
                // Ease the dorsal side of long strips into the hinge.
                // At most one percent of existing PIP mass is added.
                float t=std::clamp((fan.longest-.020f)/.004f,0.f,1.f)*
                        std::clamp((y-.007f)/.002f,0.f,1.f);
                float shift=.01f*t*b;
                a-=shift;b+=shift;
            }
        }
    }
    // Rebalancing only the short edge compresses the longer returning
    // edge. Share the correction once with the opposite side, only for
    // a simple two-root blend with no independent hinge motion.
    for(const auto& [key,d]:opposite)for(auto* w:fans.at(key).corners){
        int slot=-1;
        bool valid=true;
        for(int k=1;k<4;++k)if(w->weight[k]>0&&w->index[k]!=palm){
            if(w->index[k]!=root[d]||slot>=0)valid=false;
            slot=k;
        }
        if(!valid||slot<0)continue;
        float& adjacent=w->weight[slot];
        if(adjacent>.20f&&adjacent<.32f){
            adjacent+=.04f;
            w->weight[0]-=.04f;
        }
    }
    // The same-side edge can also collapse when its far end has a
    // weak PIP and a trace of the adjacent digit. Fade the correction
    // into that existing blend, never across a second ring of edges.
    for(const auto& [key,d]:along)for(auto* w:fans.at(key).corners){
        int slot=-1;
        float bend=0;
        bool valid=true;
        for(int k=1;k<4;++k)if(w->weight[k]>0){
            if(w->index[k]==root[d]&&slot<0)slot=k;
            else if(w->index[k]==hinge[key.second])bend+=w->weight[k];
            else if(w->index[k]!=palm)valid=false;
        }
        if(!valid||slot<0||bend<=0||bend>=.10f||w->weight[slot]>=.15f)continue;
        float shift=std::min(.03f,.35f*w->weight[slot]);
        w->weight[slot]+=shift;
        w->weight[0]-=shift;
    }
}

inline WebMoves solveWeb(ExternalRig& rig,const std::map<int,int>& digit,
                         const int (&root)[4],const RigPoint (&pivot)[4],float sign,
                         const RigPoint* middle){
    WebMoves moves;
    // Generic bend and splay ranges in degrees. Distal joints follow
    // their roots here. Separate hinge tests handle the phalanges.
    float poses[][8]{
        {0,-72,-75,-75, 0,0,6,11}, {-35,-50,-48,-42, -6,-2,5,9},
        {-45,-60,-61,-55, -13,-5,4,12}, {-70,-70,-70,-70, -6,-2,7,11},
        {8,4,3,-1, 8,1,-4,-11}
    };
    // A web carried solely by adjacent knuckles has no palm anchor.
    // Test a wider splay for this topology, keeping the original search
    // for webs already stabilized by a palm or a phalanx.
    bool unsupported=false;
    for(const auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None){
        for(size_t j=0;j<part.skin.size();++j){
            const auto& w=part.skin[j];
            auto first=digit.find(w.index[0]);
            if(first==digit.end()||root[first->second]!=w.index[0])continue;
            if(sign*(part.vertices.at(j)[0]-pivot[first->second][0])<=.006f)continue;
            int influences=0;
            bool adjacent=false;
            for(int k=1;k<4;++k)if(w.weight[k]>0){
                ++influences;
                auto other=digit.find(w.index[k]);
                adjacent=other!=digit.end()&&root[other->second]==w.index[k]&&
                         std::abs(first->second-other->second)==1;
            }
            if(influences==1&&adjacent){unsupported=true;break;}
        }
        if(unsupported)break;
    }
    if(unsupported){poses[0][4]=-10;poses[0][5]=8;}
    // The index can stay extended when the other three fingers close.
    // Include PIP flexion of incident edges in this independent solve.
    if(middle)poses[0][0]=6;
    const int steps=(unsupported?12:8)+(middle?12:0);
    using Samples=std::array<RigPoint,std::size(poses)>;
    struct Corner {
        RigPoint p;
        int first{},second{},slot{};
        std::set<RigWeight*> copies;
        std::set<int> neighbors;
        Samples initial{},change{},current{};
    };
    std::vector<Corner> points;
    std::map<std::pair<RigPoint,int>,int> lookup;
    auto pose=[&](RigPoint p,int id,int sample){
        auto key=digit.find(id);
        if(key==digit.end())return p;
        int d=key->second;
        float a=poses[sample][d]*sign*.017453293f,b=poses[sample][d+4]*sign*.017453293f;
        auto center=pivot[d];
        float x=p[0]-center[0],y=p[1]-center[1],z=p[2]-center[2];
        if(middle&&id!=root[d]){
            float turn=std::clamp(-poses[sample][d]/55.f,0.f,1.f);
            float h=-turn*sign*1.40f; // up to about 80 degrees at the PIP
            float off=middle[d][0]-center[0],dx=x-off;
            x=off+dx*std::cos(h)-y*std::sin(h);
            y=dx*std::sin(h)+y*std::cos(h);
        }
        float u=x*std::cos(b)-z*std::sin(b);
        return RigPoint{center[0]+u*std::cos(a)-y*std::sin(a),
                        center[1]+u*std::sin(a)+y*std::cos(a),
                        center[2]+x*std::sin(b)+z*std::cos(b)};
    };
    for(auto& part:rig.parts)if(part.attachment==ExternalPart::Attachment::None){
        auto corner=[&](int j){
            auto& w=part.skin.at(j);
            auto p=part.vertices.at(j);
            auto [entry,fresh]=lookup.try_emplace({p,w.index[0]},int(points.size()));
            if(fresh){
                Corner v{};
                v.p=p;v.first=w.index[0];
                int d=digit.at(v.first);
                if(root[d]==v.first&&std::abs(p[0]-pivot[d][0])>.006f)
                    for(int k=1;k<4;++k)if(w.weight[k]>0&&digit.count(w.index[k])){
                        int other=digit.at(w.index[k]);
                        if(std::abs(other-d)==1&&root[other]==w.index[k]){
                            v.slot=k;v.second=w.index[k];break;
                        }
                    }
                for(int s=0;s<int(v.current.size());++s){
                    auto a=pose(p,v.first,s),b=pose(p,v.second,s);
                    for(int c=0;c<3;++c)v.change[s][c]=b[c]-a[c];
                    for(int k=0;k<4;++k)if(w.weight[k]>0){
                        auto q=pose(p,w.index[k],s);
                        for(int c=0;c<3;++c)v.initial[s][c]+=q[c]*w.weight[k];
                    }
                }
                v.current=v.initial;
                points.push_back(std::move(v));
            }
            auto& v=points[entry->second];
            if(v.slot&&v.second==w.index[v.slot])v.copies.insert(&w);
            return entry->second;
        };
        if(part.skin.empty())continue;
        for(size_t j=2;j<part.triangles.size();j+=3){
            auto ids=&part.triangles[j-2];
            if(!std::all_of(ids,ids+3,[&](int i){return digit.count(part.skin.at(i).index[0]);}))continue;
            int tri[]{corner(ids[0]),corner(ids[1]),corner(ids[2])};
            for(int a:tri)if(points[a].slot)for(int b:tri)if(a!=b)points[a].neighbors.insert(b);
        }
    }
    auto distance=[](const RigPoint& a,const RigPoint& b){
        float e=0;
        for(int c=0;c<3;++c)e+=(a[c]-b[c])*(a[c]-b[c]);
        return std::sqrt(e);
    };
    for(int pass=0;pass<3;++pass)for(auto& [key,id]:lookup){
        auto& v=points[id];
        if(v.copies.empty()||v.neighbors.empty())continue;
        auto& w=**v.copies.begin();
        float lo=-w.weight[v.slot],hi=.49f*(w.weight[0]+w.weight[v.slot])+lo;
        if(hi<0)continue;
        float best=1.e20f,delta=0;
        for(int step=-steps;step<=steps;++step){
            float t=std::clamp(.01875f*step,lo,hi),loss=0;
            auto test=v.initial;
            for(size_t s=0;s<test.size();++s)
                for(int c=0;c<3;++c)test[s][c]+=t*v.change[s][c];
            for(int index:v.neighbors){
                auto& other=points[index];
                float length=distance(v.p,other.p);
                for(size_t s=0;s<test.size();++s){
                    float strain=std::abs(distance(test[s],other.current[s])-length)/std::max(length,.002f);
                    float excess=std::max(0.f,strain-.22f);
                    // Balance fractional strain with absolute displacement on
                    // long triangles spanning the crease (length in metres).
                    loss+=excess*excess*(middle?1.f+8000.f*length*length:1.f);
                }
            }
            loss=loss/(test.size()*v.neighbors.size())+.025f*t*t;
            if(loss<best){best=loss;v.current=test;delta=t;}
        }
        if(pass==2)for(auto copy:v.copies)moves[copy]={v.slot,delta};
    }
    return moves;
}

inline void balanceWeb(ExternalRig& rig,const std::map<int,int>& digit,
                       const int (&root)[4],const RigPoint (&pivot)[4],float sign,
                       const RigPoint* middle=nullptr){
    auto moves=solveWeb(rig,digit,root,pivot,sign,nullptr);
    if(middle){
        // Both solves start with identical bind weights. The extended
        // index pose provides evidence for its own web. Other fingers
        // curl together, so keep their original solution unless the
        // hinge changes the optimum by more than a fifth of the mass.
        for(auto [copy,change]:solveWeb(rig,digit,root,pivot,sign,middle)){
            auto& base=moves.at(copy);
            // A three-way fan can span both sides of the middle finger.
            // Moving just one pair would pinch the opposite web on release.
            int roots=0;
            for(int k=0;k<4;++k)if(copy->weight[k]>0){
                auto it=digit.find(copy->index[k]);
                if(it!=digit.end()&&root[it->second]==copy->index[k])++roots;
            }
            if(roots>2)continue;
            bool index=copy->index[0]==root[0]||copy->index[change.first]==root[0];
            if(std::abs(change.second-base.second)>(index?.04f:.20f))base=change;
        }
    }
    for(auto [copy,change]:moves){
        auto [slot,delta]=change;
        float move=std::clamp(delta,-copy->weight[slot],copy->weight[0]);
        copy->weight[0]-=move;copy->weight[slot]+=move;
    }
}
}
