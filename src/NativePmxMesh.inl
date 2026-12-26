// PMX BDEF is evaluated by the actor in source units. Keep Unity's SMR
// lighting, shadows, expression channels and BakeMesh, with a single local
// bone so the engine does not apply the same animation a second time.
auto& stream=pmxDriver.streams[Int(renderer,"GetInstanceID")];
stream.part=pmxDriver.skin.partition(partIndex,part,sides.mirroredSources);
stream.renderer=pin(renderer);
stream.mesh=pin(mesh.Get());
stream.vertices=pin(verts.Get());
stream.setPoints=require(On(mesh.Get(),"set_vertices",1),"PMX vertices");
stream.readShape=On(renderer,"GetBlendShapeWeight",1);
if(Int(mesh.Get(),"get_blendShapeCount")!=int(stream.part.channels.size())||
    (!stream.readShape&&!stream.part.channels.empty()))throw std::runtime_error("PMX shape layout");
auto storeDirections=[&](const char* getter,auto& saved){
    Pin values(*this,invoke(mesh.Get(),getter));
    if(!values.Get()||!arrayLength_(values.Get()))return static_cast<void*>(nullptr);
    if(arrayLength_(values.Get())!=part.vertices.size())throw std::runtime_error("PMX directions");
    saved.resize(part.vertices.size());
    std::memcpy(saved.data(),arrayData(values.Get()),saved.size()*sizeof(saved[0]));
    return pin(values.Get());
};
stream.normals=storeDirections("get_normals",stream.part.normals);
stream.tangents=storeDirections("get_tangents",stream.part.tangents);
stream.setNormals=require(On(mesh.Get(),"set_normals",1),"PMX normals");
stream.setTangents=require(On(mesh.Get(),"set_tangents",1),"PMX tangents");
RigWeight rigid{};rigid.weight[0]=1.f;
Pin neutralWeights(*this,array(weightClass,std::vector<RigWeight>(part.vertices.size(),rigid)));
Pin neutralBind(*this,array(matrixClass,std::vector<RigMatrix>{pmx_model::Stage::eye}));
Pin single(*this,require(arrayNew_(klass("Transform"),1),"PMX local bone"));
auto localBone=require(invoke(child.Get(),"get_transform"),"PMX renderer");
int zero=0;
void* one[]{localBone,&zero};Call(setter,single.Get(),one);
set(mesh.Get(),"set_boneWeights",neutralWeights.Get());
set(mesh.Get(),"set_bindposes",neutralBind.Get());
set(renderer,"set_sharedMesh",mesh.Get());
set(renderer,"set_bones",single.Get());
set(renderer,"set_rootBone",localBone);
