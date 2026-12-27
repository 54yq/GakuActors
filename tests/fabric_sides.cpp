#include "ExternalFabric.hpp"
#include <cassert>
using namespace GakuActors;

static void checkCoplanarShell(){
    ExternalPart p;
    p.vertices={{0,0,0},{1,0,0},{0,1,0},{1,1,0}};
    p.triangles={0,1,2,2,1,3};
    p.normals.assign(4,{0,0,1});p.uv.resize(4);p.skin.resize(4);
    ExternalCloth cloth;
    FabricSides sides;
    std::vector<DrawCorners::Color> colors(4,{81,0,0,144});
    assert(!sides.biasCoplanarShell(p,colors,1));
    sides.append(p,nullptr,cloth);
    assert(sides.added==2&&p.vertices.size()==8);
    colors.resize(8,colors[0]);
    assert(!sides.biasCoplanarShell(p,colors,0));
    // Width on one end of the second face keeps that face active.
    // On the first face only the reverse side is initially flat.
    colors[0][2]=3;colors[3][2]=colors[7][2]=0x2c;
    colors[5][2]=0x40;
    auto saved=colors;
    assert(sides.biasCoplanarShell(p,colors,3)==2);
    saved[4][2]=saved[6][2]=0x10;
    assert(colors==saved);
    colors[0][2]=0;
    assert(sides.biasCoplanarShell(p,colors,2)==3);
    saved[0][2]=saved[1][2]=saved[2][2]=0x10;
    assert(colors==saved);
    assert(!sides.biasCoplanarShell(p,colors,2)&&colors==saved);
}

static void checkBoundaryAliases(){
    using C=ExternalCloth;
    ExternalPart p;
    p.vertices={{0,0,0},{1,0,0},{0,1,0},
                {0,0,0},{2,0,0},{0,2,0},
                {0,0,0},{3,0,0},{0,3,0},
                {0,0,0},{4,0,0},{0,4,0}};
    p.triangles={0,1,2,3,4,5,6,7,8,9,10,11};
    p.normals.assign(12,{0,0,1});p.uv.resize(12);p.skin.resize(12);
    std::vector<DrawCorners::Color> colors(12);
    std::vector<C::Panel::T> tangents(12,{1,0,0,-1});
    C::Panel panel;
    panel.count=12;panel.links={{0,0},{1,1},{2,2},{3,0},{4,3},{5,4},{6,0},{9,0}};
    panel.prepareFrames(p,p.normals,tangents);
    panel.normalBuffer=panel.tangentBuffer=&panel;
    assert(panel.patches.size()==2);
    auto indices=p.triangles;
    assert(DrawCorners::reuse(indices,p,p.normals,p.skin,colors,tangents,nullptr,&panel,{})==1);
    assert(indices[9]==6&&indices[6]==6&&indices[3]==3&&indices[0]==0);
    RenderPacking pack;
    assert(pack.build(p.triangles,indices,p.vertices.size()));
    auto compact=panel;pack.remap(compact);
    assert(compact.count==11&&compact.links.size()==7);
    assert(compact.cacheRenderFrames());
    assert(compact.patchBases.size()==2&&compact.boundary.size()==2);
    auto shared=compact;
    shared.patches.push_back(shared.patches.front());
    assert(!shared.cacheRenderFrames()&&shared.patchBases.empty());
    auto changed=compact;
    changed.corners[0].rest[0]=.001f;
    assert(!changed.cacheRenderFrames()&&changed.patchBases.empty());
    std::vector<C::Node> nodes(5);
    for(auto [j,k]:panel.links)nodes[k].rest=p.vertices[j];
    std::vector<RigPoint> offsets(5);
    for(int f=0;f<64;f++){
        offsets[0][2]=.003f*f;offsets[1][2]=-.007f*f;offsets[4][2]=.002f*f;
        panel.stage(nodes,offsets);compact.stage(nodes,offsets);
        if(f)assert(panel.stagedNormals[0]!=panel.stagedNormals[3]);
        auto verify=[&](const auto& original,const auto& reduced){
            for(size_t i=0;i<indices.size();i++)
                assert(!std::memcmp(&original[i],&reduced[pack.draw[i]],sizeof(original[i])));
        };
        verify(panel.stagedPositions,compact.stagedPositions);
        verify(panel.stagedNormals,compact.stagedNormals);
        verify(panel.stagedTangents,compact.stagedTangents);
    }
    // Opposite winding, degenerate current face, no tangents and restoration.
    for(int mode=0;mode<4;mode++){
        auto v=compact.stagedPositions;
        if(mode==0)std::swap(v[1],v[2]);
        if(mode==1)v[2]=v[1];
        auto old=compact;old.patchBases.clear();
        auto n0=pack.gather(p.normals),n1=n0;
        auto t0=pack.gather(tangents),t1=t0;
        old.updateFrames(v.data(),n0.data(),mode==2?nullptr:t0.data(),mode==3);
        compact.updateFrames(v.data(),n1.data(),mode==2?nullptr:t1.data(),mode==3);
        assert(!std::memcmp(n0.data(),n1.data(),n0.size()*sizeof(n0[0])));
        assert(!std::memcmp(t0.data(),t1.data(),t0.size()*sizeof(t0[0])));
    }
    // Distinct motion or reverse-side lighting must keep the original ID.
    auto run=[&]{
        auto trial=p.triangles;
        return DrawCorners::reuse(trial,p,p.normals,p.skin,colors,tangents,nullptr,&panel,{});
    };
    panel.links.back().second=1;assert(!run());panel.links.back().second=0;
    p.normals[9][2]=-1;assert(!run());p.normals[9][2]=1;
    panel.patches[0].corner[0]=99;assert(!run());
}

// Two matching wall vertices and a cover point opposite the middle of
// a lining edge. The waist and hem are intentionally not retessellated.
static void checkLining(){
    using C=ExternalCloth;
    const C::M identity={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    C c;
    c.cloth={{{0,0,.1f},{}},{{.04f,0,.1f},{}},{{0,.06f,.1f},{}},
             {{0,0,.102f},{}},{{.04f,0,.102f},{}},{{0,.03f,.103f},{}}};
    c.faces={{0,2,1},{3,4,5}};
    c.layers={{0,3,{0,0,1}},{1,4,{0,0,1}}};
    c.prepareLining();
    assert(c.liningPoints.size()==2&&c.liningEdges.size()==1);
    c.scale=1;
    for(auto& v:c.cloth)c.posed.push_back(v.rest);
    c.offset.resize(6);
    c.blend.assign(6,identity);
    auto clean=c.offset;
    assert(!c.repairLining()&&clean==c.offset);

    // Skinning inverted a pair. Another pair still has positive depth
    // along the bone normal but is behind the tilted cloth surface.
    c.posed[3][2]=.098f;
    c.offset[0]={0,0,.010f};c.offset[2]={0,0,.04f};
    c.offset[4]={0,.008f,0};
    auto before=c.offset;
    auto at=[&](size_t i){return C::add(c.posed[i],c.offset[i]);};
    auto normal=C::unit(C::cross(C::sub(at(1),at(0)),C::sub(at(2),at(0))));
    assert(C::dot(C::sub(at(4),at(1)),normal)<0);
    assert(c.repairLining());
    for(int i=0;i<3;++i)assert(c.offset[i]==before[i]);
    assert(at(3)[2]>at(0)[2]&&C::dot(C::sub(at(4),at(1)),normal)>0);
    auto midpoint=C::mul(C::add(at(0),at(2)),.5f);
    assert(C::dot(C::sub(at(5),midpoint),normal)>0);
    auto fixed=c.offset;
    assert(!c.repairLining()&&c.offset==fixed);

    // Skinning can also cross the walls with no active leg contact.
    c.hip=0;c.left=1;c.right=2;c.used={0,1,2};
    c.skin.assign(3,identity);
    c.radial.assign(2,{0,0,1});c.outward.assign(2,0);
    for(size_t i=0;i<c.cloth.size();++i){
        auto& w=c.cloth[i].w;w.weight[0]=1;w.index[0]=i>=3?1:0;
    }
    c.skin[1][14]=-.005f;
    c.solve();
    assert(c.offset[3][2]>.003f&&c.offset[5][2]>.002f);
    c.skin[1]=identity;
    c.solve();
    assert(c.offset==clean);
}
int main(){
    {
        // A flipped winding must not change a hand or face probe's source ID.
        RenderPacking r;
        assert(r.build({0,2,1,3,4,5},{0,2,1,2,1,5},6));
        RenderLandmarks ids{r.source.size(),r.packed};
        assert(ids.lookup(3)==ids.lookup(2)&&ids.lookup(4)==ids.lookup(1));
        assert(ids.lookup(5)==3&&ids.indices.size()==6);
        bool rejected=false;
        try{ids.lookup(6);}catch(const std::out_of_range&){rejected=true;}
        assert(rejected);
        ids.indices[5]=int(ids.vertexCount);rejected=false;
        try{ids.lookup(5);}catch(const std::out_of_range&){rejected=true;}
        assert(rejected);
    }
    checkCoplanarShell();
    checkBoundaryAliases();
    checkLining();
    ExternalPart p;
    p.vertices={{0,0,0},{1,0,0},{0,1,0}};
    p.normals.assign(3,{0,0,1});p.uv={{0,0},{1,0},{0,1}};
    p.skin.resize(3);p.skin[2].weight[0]=1;
    p.triangles={0,1,2};p.morphs.push_back({"test",p.vertices});
    ExternalCloth c;
    {
        RenderPacking layout;
        const std::vector<int> original{0,1,2,3,4,5},aliases{0,1,2,0,2,5};
        assert(!layout.build(aliases,aliases,6));
        assert(!layout.build(original,{0,1,2,0,3,5},6));
        assert(!layout.build(original,original,6));
        assert(!layout.build({0,1,6,3,4,5},aliases,6));
        assert(layout.build({0,2,1,3,5,4},{0,2,1,0,5,2},6));
        assert((layout.draw==std::vector<int>{0,2,1,0,3,2}));
        assert((layout.packed==std::vector<int>{0,1,2,0,2,3}));
        assert(layout.build({0,2,1,3,5,4},{0,2,2,3,5,4},6));
        assert(layout.packed[1]==layout.packed[2]);
        assert(layout.build(original,aliases,6));
        assert(layout.draw==layout.packed);
        assert((layout.source==std::vector<int>{0,1,2,5}));
        assert((layout.packed==std::vector<int>{0,1,2,0,2,3}));
        ExternalCloth::Panel cloth;
        cloth.links={{0,0},{1,1},{2,2},{3,0},{4,2},{5,3}};
        cloth.count=6;
        auto packed=cloth;
        layout.remap(packed);
        assert(packed.links.size()==4&&packed.count==4);
        struct Rim{unsigned index;};
        std::vector<Rim> rim{{0},{3},{5}};
        layout.remap(rim);
        assert(rim.size()==2&&rim[1].index==3);
        std::vector<ExternalCloth::Node> nodes(4);
        std::vector<RigPoint> offsets(4);
        for(int frame=0;frame<100;frame++){
            for(int i=0;i<4;i++)offsets[i]={float(i+frame),float(i-frame),.002f*frame};
            cloth.stage(nodes,offsets);packed.stage(nodes,offsets);
            assert(layout.gather(cloth.stagedPositions)==packed.stagedPositions);
            for(int i:original)assert(cloth.stagedPositions[aliases[i]]==packed.stagedPositions[layout.packed[i]]);
        }
    }
    {
        auto f=p;
        f.vertices.assign(6,{1,2,3});f.uv.resize(6);f.uv.assign(6,{0,0});
        f.skin.assign(6,{});f.normals.assign(6,{0,0,1});
        f.morphs={{"moving",std::vector<RigPoint>(6)}};
        std::vector<DrawCorners::Color> colors(6);
        std::vector<DrawCorners::Tangent> tangents(6);
        std::vector<DrawCorners::UV> uv(6);
        std::vector<int> rim(6,-1),indices;
        ExternalCloth::Panel patch;
        auto run=[&]{
            indices={0,1,2,3,4,5};
            return DrawCorners::reuse(indices,f,f.normals,f.skin,colors,tangents,&uv,&patch,rim);
        };
        assert(run()==5);
        // Retain the jaw mask and the original landmark slots, including
        // coincident corners with different grip or intermediate blink data.
        {
            auto face=f;
            face.morphs.push_back({"mid_eye_l_close",std::vector<RigPoint>(6)});
            face.morphs.push_back({"grip",std::vector<RigPoint>(6)});
            face.morphs[1].delta[1][1]=.25f;
            face.morphs[2].delta[2][1]=.5f;
            face.uv[3][0]=-0.f;
            auto skinColors=colors;skinColors[4][2]=15;
            std::vector<int> jaw{5,2,1,3,4,0};
            assert(DrawCorners::reuse(jaw,face,face.normals,face.skin,skinColors,tangents,
                                      nullptr,nullptr,{})==1);
            assert((jaw==std::vector<int>{5,2,1,3,4,5}));
            assert(face.vertices.size()==6&&face.morphs[2].delta.size()==6);
            face.morphs[2].delta.pop_back();
            assert(!DrawCorners::reuse(jaw,face,face.normals,face.skin,skinColors,tangents,
                                       nullptr,nullptr,{}));
        }
        f.morphs[0].delta[1][0]=1;uv[2][1]=1;rim[3]=0;
        f.skin[4].index[2]=3;tangents[5][3]=-1;
        assert(!run());
        tangents[5][3]=0;patch.links={{0,1},{5,2}};
        assert(!run());patch.links[1].second=1;
        assert(run()==1&&indices[5]==0);
        patch.normalBuffer=&patch;patch.patches.resize(1);
        assert(!run());
    }
    ExternalCloth::Panel panel;
    panel.links={{0,0},{1,1},{2,2}};panel.count=3;
    auto closed=p;closed.vertices.push_back({0,0,1});
    closed.triangles={0,1,2,1,0,3,2,1,3,0,2,3};
    assert(FabricSides::openTriangles(closed).empty());
    auto twin=p;twin.triangles={0,1,2,2,1,0};
    assert(FabricSides::openTriangles(twin).empty());
    FabricSides sides;
    std::vector<unsigned char> mask{1,2,3};
    sides.append(p,&panel,c,&mask);
    assert(mask.size()==6&&mask[4]==3);
    assert(sides.added==1&&panel.count==6&&panel.links.size()==6);
    assert(p.vertices[4]==p.vertices[2]&&p.uv[4]==p.uv[2]&&p.normals[4][2]==-1);
    assert(p.morphs[0].delta[4]==p.vertices[2]&&p.skin[4].weight[0]==1);
    std::vector<ExternalCloth::Panel::T> tangents(6,{0,0,1,1});
    panel.prepareFrames(p,p.normals,tangents);
    auto v=p.vertices,n=p.normals;
    v[2]=v[4]={0,0,1};
    panel.updateFrames(v.data(),n.data(),tangents.data(),false);
    assert(n[0][1]<-.999f&&n[3][1]>.999f&&tangents[0][1]<-.999f&&tangents[0][3]==1);
    panel.updateFrames(v.data(),n.data(),tangents.data(),true);
    assert(n==p.normals&&tangents[0][2]==1);
    {
        auto q=panel;
        q.normalBuffer=q.tangentBuffer=&q;
        std::vector<ExternalCloth::Node> nodes(3);
        for(int i=0;i<3;i++)nodes[i].rest=p.vertices[i];
        std::vector<RigPoint> offsets(3);
        for(int j=0;j<100;++j){
            offsets[2]={.001f*j,-.01f*j,.03f*j};
            auto expected=p.vertices,original=n,staged=n;
            auto t=tangents,u=tangents;
            t[4][3]=u[4][3]=-1;
            for(auto [k,i]:q.links)expected[k]=ExternalCloth::add(nodes[i].rest,offsets[i]);
            panel.updateFrames(expected.data(),original.data(),t.data(),false);
            q.stage(nodes,offsets);
            q.copyFrames(staged.data(),u.data());
            assert(expected==q.stagedPositions&&original==staged&&t==u);
        }
    }
    ExternalRig rig;rig.parts.resize(1);
    rig.parts[0].normals={{0,0,-1},{0,0,1},{0,0,1}};
    c.cloth={{{0,0,.12f},{}},{{0,0,.124f},{}},{{0,0,.2f},{}}};
    c.parts.resize(1);c.parts[0].links={{0,0},{1,1},{2,2}};
    c.pairLayers(rig);
    assert(c.layers.size()==1&&c.layers[0].inner==0&&c.layers[0].outer==1);
    auto lined=p;lined.triangles.resize(3);
    FabricSides lining;lining.append(lined,&c.parts[0],c);
    assert(!lining.added);
    c.posed={{0,0,.12f},{0,0,.124f}};c.offset={{0,0,.03f},{.01f,0,.01f}};
    c.blend.resize(2);c.blend[1][10]=1;
    c.preserveLayers();
    assert(c.offset[1][2]>.029f&&c.offset[1][0]==.01f&&c.offset[0][2]==.03f);
    auto stable=c.offset;c.preserveLayers();
    assert(std::abs(stable[1][2]-c.offset[1][2])<1.e-6f);
}
