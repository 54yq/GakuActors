#include "ExternalFbx.hpp"
#include "ExternalCgssHead.hpp"
#include "../vendor/ufbx/ufbx.c"
#include <map>
#include <algorithm>
#include <memory>
#include <cmath>
namespace GakuActors {
ExternalRig ReadExternalRig(const std::filesystem::path& source){
    namespace fs=std::filesystem;
    std::ifstream stream(source,std::ios::binary|std::ios::ate);
    auto size=stream.tellg();
    if(size<=0 || size>128*1024*1024)throw std::runtime_error("FBX missing or exceeds 128 MB");
    std::vector<char> bytes(static_cast<size_t>(size));
    if(!stream.seekg(0).read(bytes.data(),size))throw std::runtime_error("FBX read failed");
    ufbx_load_opts opts{};
    opts.target_axes=ufbx_axes_left_handed_y_up;
    opts.target_unit_meters=1.0;
    opts.temp_allocator.memory_limit=512*1024*1024;
    opts.result_allocator.memory_limit=512*1024*1024;
    opts.ignore_animation=true;
    opts.generate_missing_normals=true;
    opts.load_external_files=false;
    ufbx_error error{};
    std::unique_ptr<ufbx_scene,decltype(&ufbx_free_scene)> scene(ufbx_load_memory(bytes.data(),bytes.size(),&opts,&error),ufbx_free_scene);
    if(!scene)throw std::runtime_error("FBX parse failed");
    ExternalRig rig;
    CgssHead::Controls controls;
    auto& parts=rig.parts;
    std::map<ufbx_skin_cluster*,int> ids;
    size_t morphBytes=0;
    size_t count=0,textureBytes=0;
    for(auto node:scene->nodes){
        auto mesh=node->mesh;if(!mesh||!mesh->num_triangles)continue;
        if(!mesh->vertex_uv.exists || mesh->num_triangles>300000-count)throw std::runtime_error("Missing UV or too many triangles");
        count+=mesh->num_triangles;
        if(mesh->skin_deformers.count!=1)throw std::runtime_error("Expected one skin per mesh");
        auto normalMatrix=ufbx_matrix_for_normals(&node->geometry_to_world);
        auto skin=mesh->skin_deformers[0];
        std::vector<int> clusterIds;
        for(auto cluster:skin->clusters){
            if(!cluster->bone_node)throw std::runtime_error("Invalid FBX cluster");
            auto [it,added]=ids.emplace(cluster,static_cast<int>(ids.size()));
            if(added){
                auto v=cluster->bind_to_world.cols[3];
                if(!(std::abs(v.x)<100 && std::abs(v.y)<100 && std::abs(v.z)<100))throw std::runtime_error("Invalid bone origin");
                rig.bones.emplace_back(cluster->bone_node->name.data,cluster->bone_node->name.length);
                auto parent=cluster->bone_node->parent;
                rig.parents.emplace_back(parent&&parent->name.length?std::string(parent->name.data,parent->name.length):std::string{});
                rig.origins.push_back({float(v.x),float(v.y),float(v.z)});
            }
            clusterIds.push_back(it->second);
        }
        std::vector<ufbx_blend_channel*> shapes;
        for(auto d:mesh->blend_deformers)for(auto c:d->channels)if(c->target_shape)shapes.push_back(c);
        morphBytes+=mesh->num_triangles*3*shapes.size()*sizeof(RigPoint);
        if(shapes.size()>256||morphBytes>192*1024*1024)throw std::runtime_error("Excessive morph data");
        std::map<unsigned,size_t> groups;
        std::vector<uint32_t> indices(mesh->max_face_triangles*3);
        for(size_t f=0;f<mesh->faces.count;f++){
            auto face=mesh->faces[f];if(face.num_indices<3)continue;
            unsigned slot=mesh->face_material.count?mesh->face_material[f]:0;
            if(slot>=node->materials.count)throw std::runtime_error("Missing FBX material");
            if(!groups.count(slot)){
                auto mat=node->materials[slot];
                auto tex=mat->pbr.base_color.texture;
                if(!tex)tex=mat->fbx.diffuse_color.texture;
                if(!tex)throw std::runtime_error(std::string("Missing base color: ")+mat->name.data);
                auto name=tex->relative_filename.length?tex->relative_filename:tex->filename;
                auto file=fs::u8path(name.data,name.data+name.length).filename();
                auto path=source.parent_path()/file;
                if(file.empty()||!fs::is_regular_file(path))throw std::runtime_error("Missing adjacent texture");
                auto n=fs::file_size(path);
                if(n>32*1024*1024||(textureBytes+=n)>192*1024*1024||parts.size()>=128)throw std::runtime_error("Too many materials or textures");
                groups[slot]=parts.size();parts.emplace_back().texture=path;
                parts.back().meshName.assign(node->name.data,node->name.length);
                if(mat->name.length)parts.back().authoredName.assign(mat->name.data,mat->name.length);
                if(std::string_view(mat->name.data,mat->name.length).starts_with("ActorsHair_"))
                    parts.back().meshName="ActorsHair";
                for(auto c:shapes)parts.back().morphs.push_back({std::string(c->name.data,c->name.length),{}});
            }
            auto& part=parts[groups.at(slot)];
            auto num=ufbx_triangulate_face(indices.data(),indices.size(),mesh,face);
            for(size_t k=0;k<num*3;k++){
                auto i=indices[k];auto p=ufbx_transform_position(&node->geometry_to_world,ufbx_get_vertex_vec3(&mesh->vertex_position,i));
                auto uv=ufbx_get_vertex_vec2(&mesh->vertex_uv,i);
                if(!(std::abs(p.x)<100&&std::abs(p.y)<100&&std::abs(p.z)<100&&std::isfinite(uv.x)&&std::isfinite(uv.y)))throw std::runtime_error("Invalid FBX coordinates");
                part.triangles.push_back(static_cast<int>(part.vertices.size()));
                part.vertices.push_back({float(p.x),float(p.y),float(p.z)});
                auto normal=ufbx_vec3_normalize(ufbx_transform_direction(&normalMatrix,ufbx_get_vertex_vec3(&mesh->vertex_normal,i)));
                part.normals.push_back({float(normal.x),float(normal.y),float(normal.z)});
                auto vi=mesh->vertex_indices[i];
                if(part.meshName=="ActorsHair"&&part.authoredName.starts_with("ActorsHair_"))controls[groups.at(slot)].push_back(vi);
                if(vi>=skin->vertices.count)throw std::runtime_error("Invalid control point");
                auto sv=skin->vertices[vi];
                RigWeight w{};float total=0;
                for(uint32_t b=0;b<sv.num_weights;b++){
                    auto value=skin->weights[sv.weight_begin+b];
                    if(value.weight<=0)continue;
                    if(b>=4)throw std::runtime_error("More than four skin influences");
                    w.index[b]=clusterIds.at(value.cluster_index);
                    w.weight[b]=float(value.weight);total+=w.weight[b];
                }
                if(!(total>0 && std::isfinite(total)))throw std::runtime_error("Unweighted vertex");
                for(auto& t:w.weight)t/=total;
                part.skin.push_back(w);
                for(size_t j=0;j<shapes.size();j++){
                    auto v=ufbx_transform_direction(&node->geometry_to_world,ufbx_get_blend_shape_vertex_offset(shapes[j]->target_shape,vi));
                    if(!(std::abs(v.x)<5 && std::abs(v.y)<5 && std::abs(v.z)<5))throw std::runtime_error("Invalid shape offset");
                    part.morphs[j].delta.push_back({float(v.x),float(v.y),float(v.z)});
                }
                part.uv.push_back({float(uv.x),float(uv.y)});
            }
        }
    }
    if(!count||parts.empty())throw std::runtime_error("Empty FBX");
    auto has=[&](const char* k){return std::find(rig.bones.begin(),rig.bones.end(),k)!=rig.bones.end();};
    if(has("KOSHI")&&has("KATA_L"))rig.profile="MLTD";
    else if(has("Hips")&&has("LeftArm"))rig.profile=has("LeftArm1_rot")?"SCSP":"Humanoid";
    else if(has("Hip")&&has("Wrist_L"))rig.profile=has("Ankle_offset_L")?"UMA":"CGSS";
    else if(has("Hip")&&has("Left_Arm")&&has("Right_Arm")&&has("Left_Thigh")&&has("Right_Thigh")
            &&has("Left_Wrist")&&has("Right_Wrist")&&has("Waist")&&has("Chest")){
        rig.profile="SEKAI";
        // Keep the cluster indices and bind origins of the separate face and body skins.
        // Translate each source name once (Waist -> Spine, Spine -> Spine1).
        std::map<std::string,std::string> names{
            {"Hip","Hips"},{"Waist","Spine"},{"Spine","Spine1"},{"Chest","Spine2"}};
        for(std::string side:{"Left","Right"}){
            auto prefix=side+"_";
            for(auto [src,dst]:std::map<std::string,std::string>{
                {"Shoulder","Shoulder"},{"Arm","Arm"},{"Elbow","ForeArm"},{"Wrist","Hand"},
                {"Thigh","UpLeg"},{"Knee","Leg"},{"Ankle","Foot"},{"Toe","ToeBase"},
                {"ArmRoll","Arm_Roll_H"},{"ForeArmRoll","ForeArm_Roll_H"},
                {"EllbowSupport","ForeArm"},{"ElbowSupport","ForeArm"}})
                names[prefix+src]=side+dst;
            names[prefix+"AssistHip"]="Hips";
            for(std::string finger:{"Thumb","Index","Middle","Ring","Pinky"})
                for(int i=1;i<=3;++i)
                    names[prefix+finger+"_0"+std::to_string(i)]=side+"Hand"+finger+std::to_string(i);
        }
        for(auto list:{&rig.bones,&rig.parents})
            for(auto& bone:*list)if(auto it=names.find(bone);it!=names.end())bone=it->second;
    }
    else throw std::runtime_error("Unknown skeleton profile");
    CgssHead::repair(rig,controls);
    return rig;
}
std::vector<ExternalPart> ReadExternalFbx(const std::filesystem::path& source){
    return ReadExternalRig(source).parts;
}
}
