use super::{external, model, rows, s, strings, Manager, OutfitSlot};
use serde_json::{Value, json};
use slint::{ComponentHandle, Model};
use std::{process::Command,os::windows::process::CommandExt};

fn worker(mode: &str) -> Command {
    let library = external::folder();
    let root = library.parent().unwrap();
    let mut cmd = Command::new(root.join("ResourceBackend/.venv/Scripts/python.exe"));
    cmd.args(["-I","-B","-X","utf8"])
        .arg(root.join("Import/tools/ExternalModel/import_job.py"))
        .arg(library).arg(mode).creation_flags(0x08000000);
    cmd
}

pub(super) fn compose_and_load(ui:&Manager,instance:&Value,carrier:&str){
    if ui.get_ext_busy(){return}
    let Some(req)=super::outfit::request(ui).filter(|r|r["parts"].is_object()) else{
        ui.set_mix_status("请先选齐造型部件".into());return
    };
    let context=json!([instance,carrier]).to_string();
    let weak=ui.as_weak();
    ui.set_ext_busy(true);
    ui.set_mix_status("正在拼装所选部件…".into());
    std::thread::spawn(move||{
        let mut job=req.clone();
        job["runtime"]=json!(true);
        let result=worker("--compose").arg(job.to_string()).output();
        let _=weak.upgrade_in_event_loop(move|ui|{
            ui.set_ext_busy(false);
            if !ui.get_outfit_open(){return}
            if super::outfit::request(&ui).as_ref()!=Some(&req){
                ui.set_mix_status("搭配已变更，请重新载入".into());return
            }
            let Ok(out)=result else{ui.set_mix_status("无法启动拼装工具".into());return};
            let row:Value=serde_json::from_slice(&out.stdout).unwrap_or_default();
            if !out.status.success() || row["outfit"]!=req["parts"] || s(&row,"id").is_empty(){
                ui.set_mix_status(row["error"].as_str().unwrap_or("拼装失败，请检查部件库").into());return
            }
            let mut data:Value=serde_json::from_str(ui.get_mix_data().as_str()).unwrap_or_default();
            let Some(cards)=data["cards"].as_array_mut() else{return};
            cards.push(json!({"id":row["id"],"outfit":row["outfit"]}));
            ui.set_mix_data(data.to_string().into());
            ui.invoke_action("mix-spawn".into(),context.into());
        });
    });
}

fn accessories(key:&str,frames:&mut [Vec<u8>])->Result<u8,String>{
    let library=external::folder();
    if key.is_empty(){return Ok(0)}
    let mut cmd=Command::new(library.parent().unwrap().join("GakuActors.Convert.exe"));
    cmd.arg("--wearables").arg(library.join(format!("{key}.json")));
    let stamp=std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_nanos();
    let dir=std::env::temp_dir().join(format!("actors-wear-{}-{stamp}",std::process::id()));
    let render=std::fs::create_dir(&dir).is_ok();
    if render{cmd.arg(&dir);}
    let output=cmd.creation_flags(0x08000000).output();
    if render {
        for (i,frame) in frames.iter_mut().enumerate(){
            let file=dir.join(format!("{i}.png"));
            if let Ok(bytes)=std::fs::read(&file){
                *frame=bytes;
                let _=std::fs::remove_file(file);
            }
        }
        let _=std::fs::remove_dir(dir);
    }
    let output=output.map_err(|e|e.to_string())?;
    if !output.status.success(){return Err("读取配饰失败，请检查 FBX 源文件和转换工具。".into())}
    String::from_utf8_lossy(&output.stdout).trim().parse::<u8>().map_err(|_|"无法识别配饰清单".into())
}

pub(super) fn wear_mask(ui:&Manager)->u8{
    u8::from(ui.get_wear_head()) | u8::from(ui.get_wear_eyes())<<1 |
        u8::from(ui.get_wear_ear())<<2 | u8::from(ui.get_wear_face())<<3
}

pub(super) fn update_wear(ui:&Manager){
    let mask=wear_mask(ui) as usize;
    let frame=ui.get_wear_frames().row_data(mask).filter(|v|v.size().width>0);
    ui.set_wear_dynamic(frame.is_some());
    let fallback=ui.get_external_models().row_data(ui.get_ext_index() as usize).map(|v|v.head);
    ui.set_wear_picture(frame.or(fallback).unwrap_or_default());
}

fn source_picture(key:&str,head:bool)->Option<slint::Image>{
    if key.is_empty()||key.len()>64||!key.bytes().all(|b|b.is_ascii_alphanumeric()||b==b'_'||b==b'-'){return None}
    let file=external::folder().join(format!("{key}.json"));
    if file.metadata().ok()?.len()>65536{return None}
    let v:Value=serde_json::from_slice(&std::fs::read(file).ok()?).ok()?;
    let path=if head&&!s(&v,"portrait").is_empty(){"portrait"}else{"full"};
    if head&&s(&v,path)==s(&v,"full"){
        return external::portrait(s(&v,path)).or_else(||external::picture(s(&v,path)))
    }
    external::picture(s(&v,path))
}

fn update_example(ui:&Manager,person:&Value,changed:Option<usize>){
    clear_preview(ui);
    let selected=request(ui,person).unwrap_or_default();
    let parts=&selected["parts"];
    let slots=rows(person,"slots");
    let key=changed.and_then(|i|slots.get(i)).map(|r|s(r,"key"));
    let presets=rows(person,"presets");
    let exact=presets.iter().find(|v|v["parts"]==*parts);
    let matching=presets.iter().filter(|v|key.is_some_and(|k|v["parts"][k]==parts[k]));
    let fallback=presets.iter().filter(|v|key.is_none()&&v["parts"]["dress"]==parts["dress"]);
    let mut label="暂无对应示例";
    let mut picture=None;
    for card in exact.into_iter().chain(matching).chain(fallback){
        let head=key.is_some_and(|k|k!="dress");
        if let Some(image)=source_picture(s(card,"id"),head){
            picture=Some(image);
            label=if card["parts"]==*parts{"套装示例"}else{"所选部件 · 来源示例"};
            break
        }
    }
    ui.set_outfit_caption(label.into());
    ui.set_outfit_picture(picture.unwrap_or_default());
}

fn scan() -> Result<Vec<Value>,String> {
    let output = worker("--wardrobe").output().map_err(|e|e.to_string())?;
    if !output.status.success() {
        let error: Value = serde_json::from_slice(&output.stdout).unwrap_or_default();
        return Err(error["error"].as_str().unwrap_or("无法读取造型部件库").to_owned());
    }
    serde_json::from_slice(&output.stdout).map_err(|e|e.to_string())
}

pub(super) fn describe(parts:&Value)->String{
    let code=|key:&str|s(parts,key).rsplit('/').next().unwrap_or("").trim_end_matches(".prefab");
    let dress=code("dress").trim_start_matches("m_dress_");
    let hair=code("hair").trim_start_matches("m_hair_");
    let mut names=vec![format!("服装 {}",dress.split('_').next().unwrap_or(dress)),
        format!("发型 {}",hair.split('_').nth(1).unwrap_or(hair))];
    for (key,title) in [("headwear","头饰"),("glasses","眼镜"),("earring","耳饰"),("acce9","妆容"),("eye_l","美瞳")]{
        if !code(key).is_empty(){names.push(title.to_owned())}
    }
    names.join(" · ")
}
pub(super) fn select(ui:&Manager, person:&Value, preset:usize) {
    let presets=rows(person,"presets");
    let mut names=vec!["自定义搭配".to_owned()];
    let mut tags=vec![String::new()];
    for p in &presets{
        let mut name=describe(&p["parts"]);
        tags.push(if p["official"]==true{"原套装".to_owned()}else{String::new()});
        if names.contains(&name){name=format!("{name} · {}",s(p,"label"))}
        names.push(name);
    }
    ui.set_outfit_presets(strings(names));
    ui.set_preset_tags(strings(tags));
    ui.set_outfit_preset(preset as i32);
    let parts=preset.checked_sub(1).and_then(|i|presets.get(i)).map(|p|&p["parts"]);
    let slots=rows(person,"slots");
    ui.set_outfit_ready(!slots.is_empty() && slots.iter().all(|r|!rows(r,"choices").is_empty()));
    ui.set_outfit_slots(model(slots.iter().map(|slot|{
        let choices=rows(slot,"choices");
        let picked=parts.and_then(|p|choices.iter().position(|c|c["id"]==p[s(slot,"key")])).unwrap_or(0);
        let mut labels:Vec<_>=choices.iter().map(|c|s(c,"label").to_owned()).collect();
        if labels.is_empty(){labels.push("尚未导入".to_owned())}
        let key=s(slot,"key");
        let tags=choices.iter().map(|c|{
            let source=s(c,"sourceName");
            if !source.is_empty(){return source.to_owned()}
            if !s(c,"id").is_empty() && presets.iter().any(|p|p["official"]==true && p["parts"][key]==c["id"]){
                return "原套装".to_owned()
            }
            String::new()
        }).collect();
        OutfitSlot{tags:strings(tags),title:if key=="headwear"{"帽子 / 发饰"}else{s(slot,"name")}.into(),choices:strings(labels),picked:picked as i32,
            accessory:!matches!(key,"head"|"hair"|"dress")}
    }).collect()));
    update_accessory_count(ui);
    update_example(ui,person,None);
}

fn update_accessory_count(ui:&Manager){
    let slots=ui.get_outfit_slots();
    let count=(0..slots.row_count()).filter(|&i|slots.row_data(i).is_some_and(|s|s.accessory && s.picked>0)).count();
    ui.set_ext_acc_count(count as i32);
}

pub(super) fn show(ui:&Manager, people:Vec<Value>){
    let key=ui.get_external_models().row_data(ui.get_ext_index().max(0) as usize)
        .map(|row|row.key).unwrap_or_default();
    let mut chosen=(0,0);
    for (i,p) in people.iter().enumerate(){
        if let Some(j)=rows(p,"presets").iter().position(|v|s(v,"id")==key.as_str()){
            chosen=(i,j+1);
            break;
        }
    }
    ui.set_outfit_people(strings(people.iter().map(|p|s(p,"name").to_owned()).collect()));
    ui.set_outfit_person(chosen.0 as i32);
    ui.set_outfit_data(serde_json::to_string(&people).unwrap().into());
    select(ui,people.get(chosen.0).unwrap_or(&Value::Null),chosen.1);
    let dir=external::folder().parent().unwrap().join("ModelPreview");
    ui.set_orbit_installed(dir.join("orbit.py").is_file()&&dir.join("GakuActors.Preview.exe").is_file());
    ui.set_tryon_installed(dir.join("preview.py").is_file()&&dir.join("GakuActors.Preview.exe").is_file());
    let inline=ui.get_orbit_installed()&&dir.join("inline.py").is_file();
    ui.set_inline_available(inline);
    ui.set_inline_enabled(inline);
    ui.set_naming(false);
    ui.set_delete_index(0);
    ui.set_save_name("".into());
    ui.set_outfit_open(true);

}

pub(super) fn request(ui:&Manager, person:&Value)->Option<Value>{
    let mut parts=json!({});
    for (i,slot) in rows(person,"slots").iter().enumerate(){
        let picked=ui.get_outfit_slots().row_data(i)?.picked;
        let id=slot["choices"][picked as usize]["id"].as_str()?;
        if !id.is_empty(){parts[s(slot,"key")]=json!(id)}
    }
    let mut req=json!({"actor":person["actor"],"parts":parts});
    if ui.get_cross_parts(){req["cross"]=json!(true)}
    Some(req)
}

fn clear_preview(ui:&Manager){
    ui.set_orbit_status("".into());
    ui.set_tryon_ticket(ui.get_tryon_ticket().wrapping_add(1));
    ui.set_tryon_frames(model(Vec::new()));
    ui.set_tryon_angle(0);
    ui.set_tryon_head(false);
    ui.set_tryon_message("".into());
}

pub(super) fn render_preview(data:&Value)->Result<Vec<image::RgbaImage>,String>{
    use base64::{Engine,engine::general_purpose::STANDARD};
    let library=external::folder();
    let root=library.parent().unwrap();
    let output=Command::new(root.join("ResourceBackend/.venv/Scripts/python.exe"))
        .args(["-I","-B","-X","utf8"]).arg(root.join("ModelPreview/preview.py"))
        .arg(&library).arg(data.to_string()).creation_flags(0x08000000)
        .output().map_err(|_|"无法启动预览组件".to_owned())?;
    let result:Value=serde_json::from_slice(&output.stdout).map_err(|_|"预览组件未返回有效图片".to_owned())?;
    if !output.status.success(){return Err(result["error"].as_str().unwrap_or("渲染失败").to_owned())}
    let frames=result["frames"].as_array().filter(|xs|xs.len()==16).ok_or("预览视角不完整")?;
    frames.iter().map(|frame|{
        let bytes=STANDARD.decode(frame.as_str().unwrap_or("")).map_err(|_|"预览数据无效")?;
        image::load_from_memory(&bytes).map(|p|p.into_rgba8()).map_err(|_|"预览图无法解码".into())
    }).collect()
}

pub(super) fn orbit(ui:&Manager,data:Value){
    if ui.get_orbit_busy()||!ui.get_orbit_installed(){return}
    ui.set_orbit_busy(true);
    ui.set_orbit_status("正在准备三维网格和贴图…".into());
    let weak=ui.as_weak();
    let library=external::folder();
    let ticket=ui.get_tryon_ticket();
    std::thread::spawn(move||{
        let root=library.parent().unwrap();
        let result=Command::new(root.join("ResourceBackend/.venv/Scripts/python.exe"))
            .args(["-I","-B","-X","utf8"]).arg(root.join("ModelPreview/orbit.py"))
            .arg(&library).arg(data.to_string()).creation_flags(0x08000000).output();
        let msg=match result{
            Ok(out) if out.status.success()=>"已打开独立预览。拖动旋转，滚轮缩放，右键平移。".to_owned(),
            Ok(out)=>serde_json::from_slice::<Value>(&out.stdout).ok()
                .and_then(|v|v["error"].as_str().map(str::to_owned)).unwrap_or_else(||"无法打开预览，请检查模型与显卡环境".into()),
            Err(_)=>"无法启动预览组件".to_owned()
        };
        let _=weak.upgrade_in_event_loop(move|ui|{
            ui.set_orbit_busy(false);
            if ticket==ui.get_tryon_ticket(){ui.set_orbit_status(msg.chars().take(70).collect::<String>().into());}
        });
    });
}

fn start_preview(ui:&Manager,data:Value){
    if ui.get_tryon_busy()||!ui.get_tryon_installed(){return}
    clear_preview(ui);
    let ticket=ui.get_tryon_ticket();
    ui.set_tryon_busy(true);
    ui.set_tryon_message("正在读取当前搭配的网格和贴图…".into());
    let weak=ui.as_weak();
    std::thread::spawn(move||{
        let result=render_preview(&data);
        let _=weak.upgrade_in_event_loop(move|ui|{
            ui.set_tryon_busy(false);
            if !ui.get_outfit_open()||ui.get_tryon_ticket()!=ticket{return}
            match result{
                Ok(frames)=>{
                    ui.set_tryon_frames(model(frames.into_iter().map(|rgba|{
                        slint::Image::from_rgba8(slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(
                            rgba.as_raw(),rgba.width(),rgba.height()))
                    }).collect()));
                    ui.set_tryon_message("已按当前部件拼装。更换部件后可重新预览。".into());
                }
                Err(e)=>ui.set_tryon_message(e.chars().take(72).collect::<String>().into())
            }
        });
    });
}

pub fn action(ui:&Manager,action:&str,arg:&str){
    if action=="tryon-clear"{clear_preview(ui);return}
    if ui.get_ext_busy(){return}
    if action=="outfit-sync" {
        external::run_import(ui,worker("--sync-outfits"),false);
        return
    }
    if action=="outfit-complete"{
        let Some(card)=ui.get_external_models().row_data(ui.get_ext_index() as usize) else{return};
        if !card.set_card.is_empty(){
            ui.set_ext_query("".into());
            external::load(ui,card.set_card.as_str());
        }else if !card.set_code.is_empty(){
            let mut cmd=worker("--complete");
            cmd.arg(card.set_code.as_str());
            external::run_import(ui,cmd,false);
        }
        return
    }
    if action=="outfit-open"{
        let mode = match arg {
            "native" => super::outfit::OpenMode::Native,
            "native-from-card" => super::outfit::OpenMode::NativeFromCard,
            "external" => super::outfit::OpenMode::External,
            _ => super::outfit::OpenMode::Auto,
        };
        ui.set_ext_busy(true);
        ui.set_ext_feedback("正在读取造型部件…".into());
        let key=if mode==super::outfit::OpenMode::Native {
            String::new()
        }else{
            ui.get_external_models().row_data(ui.get_ext_index() as usize)
                .map(|r|r.key.to_string()).unwrap_or_default()
        };
        let weak=ui.as_weak();
        std::thread::spawn(move||{
            let result=scan();
            let cards=super::outfit::manifests();
            let mut frames=vec![Vec::new();16];
            let detected=if key.is_empty(){Ok(0)}else{accessories(&key,&mut frames)};
            let _=weak.upgrade_in_event_loop(move|ui|{
                ui.set_ext_busy(false);
                ui.set_ext_feedback("".into());
                if mode!=super::outfit::OpenMode::Native {
                    let current=ui.get_external_models().row_data(ui.get_ext_index() as usize)
                        .map(|r|r.key.to_string()).unwrap_or_default();
                    if current!=key{ui.set_ext_feedback("所选模型已变化，请重新打开换衣间".into());return}
                }
                ui.set_wear_frames(model(frames.into_iter().map(|bytes|{
                    image::load_from_memory(&bytes).ok().map(|im|{
                        let rgba=im.to_rgba8();
                        slint::Image::from_rgba8(slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(
                            rgba.as_raw(),rgba.width(),rgba.height()))
                    }).unwrap_or_default()
                }).collect()));
                let mask=detected.as_ref().copied().unwrap_or(0);
                ui.set_wear_source(key.into());
                ui.set_wear_mode(matches!(mode,super::outfit::OpenMode::Native|super::outfit::OpenMode::NativeFromCard) || mask!=0);
                ui.set_has_headwear(mask&1!=0);
                ui.set_has_glasses(mask&2!=0);
                ui.set_has_earring(mask&4!=0);
                ui.set_has_facewear(mask&8!=0);
                ui.set_wear_head(mask&1!=0);
                ui.set_wear_eyes(mask&2!=0);
                ui.set_wear_ear(mask&4!=0);
                ui.set_wear_face(mask&8!=0);
                update_wear(&ui);
                ui.set_wear_note(match detected{
                    Err(e)=>e,
                    Ok(0)=>"未识别到可独立佩戴的配饰，保留原模型。".into(),
                    _=>"已自动分出以下配饰，勾选要佩戴的部件。".into()
                }.into());
                let people=result.unwrap_or_else(|error|{ui.set_ext_feedback(error.into());vec![]});
                let selected=ui.get_wear_source();
                super::outfit::init_mode(&ui,people,cards,selected.as_str(),mode);
                super::outfit::fit_async(&ui);
                ui.invoke_action("inline-refresh".into(),"".into());
            });
        });
        return
    }
    let Ok(people)=serde_json::from_str::<Vec<Value>>(ui.get_outfit_data().as_str()) else{return};
    let Some(person)=people.get(ui.get_outfit_person() as usize) else{return};
    match action{
        "outfit-person"=>select(ui,person,0),
        "outfit-original"=>{
            let Some(data)=request(ui,person) else{return};
            if let Some(i)=rows(person,"presets").iter().position(|p|
                p["official"]==true && p["parts"]["dress"]==data["parts"]["dress"]){
                clear_preview(ui);
                select(ui,person,i+1);
                ui.set_mix_status("已恢复配套部件，原角色卡保持不变".into());
            }else{
                ui.set_mix_status("未找到完整套装，请在角色卡中补全或导入配套部件".into());
            }
        }
        "outfit-preset"=>select(ui,person,ui.get_outfit_preset() as usize),
        "outfit-pick"=>{
            let Some((i,n))=arg.split_once(':') else{return};
            let (Ok(i),Ok(n))=(i.parse::<usize>(),n.parse::<usize>()) else{return};
            let slots=ui.get_outfit_slots();
            if let Some(mut slot)=slots.row_data(i){
                if n>=slot.choices.row_count(){return}
                slot.picked=n as i32;
                slots.set_row_data(i,slot);
                ui.set_outfit_preset(0);
                update_accessory_count(ui);
                update_example(ui,person,Some(i));
            }
        }
        "orbit-start" if ui.get_outfit_ready()=>{
            if let Some(data)=request(ui,person){orbit(ui,data)}
        }
        "tryon-start" if ui.get_outfit_ready()=>{
            if let Some(data)=request(ui,person){start_preview(ui,data)}
        }
        "outfit-build" if ui.get_outfit_ready()=>{
            clear_preview(ui);
            if let Some(data)=request(ui,person){
                let mut cmd=worker("--compose");
                cmd.arg(data.to_string());
                ui.set_outfit_open(false);
                external::run_import(ui,cmd,false);
            }
        }
        _=>{}
    }
}
