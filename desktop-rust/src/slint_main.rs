#![windows_subsystem = "windows"]
#[rustfmt::skip]
#[path="main.rs"] #[allow(dead_code)] mod legacy;
mod slint_ui;
mod face_tuning;
mod external;
mod wardrobe;
mod outfit;
mod inline_preview;
mod single_instance;
#[cfg(test)]
mod desktop_visual_checks;
mod offline_catalog;
mod model_parts;
mod offline_presets;
mod color_dialog;
mod scene_tree;
mod scene_workspace;
mod motion_assets;
mod people_catalog;
mod picture_check;
mod music_window;
mod resource_library;
mod version_check;
use slint_ui::*;
use slint::{ComponentHandle,Model,ModelRc,VecModel,SharedString,Image,SharedPixelBuffer,Rgba8Pixel};
use serde_json::{json,Value};
use std::{rc::Rc,cell::RefCell,collections::{BTreeMap,HashMap,HashSet,VecDeque},sync::{mpsc,Arc,Mutex},time::{Duration,Instant}};

const PAGE:usize=24;
const CACHE:usize=128;
const PICTURE_RETRY:Duration=Duration::from_secs(5);
type PictureQueue = Arc<Mutex<VecDeque<(String, Value)>>>;
fn s<'a>(v:&'a Value,k:&str)->&'a str {v[k].as_str().unwrap_or("")}
fn rows(v:&Value,k:&str)->Vec<Value>{v[k].as_array().cloned().unwrap_or_default()}
fn flag(v:&Value,k:&str)->bool{v[k].as_bool().unwrap_or(false)}
// Canonical display is [-180, 180); the plugin accepts equivalent 0–360°.
fn signed_yaw(value:f64)->f64 {(value+180.0).rem_euclid(360.0)-180.0}
#[cfg(test)] mod actor_identity_tests {
    use super::{reference_labels, resolve_actor_identity, ActorIdentity};
    use serde_json::json;

    #[test]
    fn resolves_live_controller_prefix_asset_and_preset_names() {
        let chars = vec![
            json!({"id": "ssmk", "name": "紫云清夏"}),
            json!({"id": "hski", "name": "花海咲季"}),
            json!({"id": "hkne", "name": "冰渡香名江"}),
            json!({"id": "fktn", "name": "藤田琴音"}),
        ];
        let presets = vec![
            json!({"id": "custom-1", "character": "ssmk", "name": "紫云清夏 · 自定义"}),
        ];

        assert_eq!(
            resolve_actor_identity(&json!({"name": "ssmk | CampusActorController(Clone)"}), &chars, &presets),
            ActorIdentity {
                char_id: "ssmk".into(),
                display_name: "紫云清夏".into(),
                object_name: "ssmk | CampusActorController(Clone)".into(),
            }
        );
        assert_eq!(
            resolve_actor_identity(&json!({"name": "hkne | CampusActorController"}), &chars, &presets),
            ActorIdentity {
                char_id: "hkne".into(),
                display_name: "冰渡香名江".into(),
                object_name: "hkne | CampusActorController".into(),
            }
        );
        assert_eq!(
            resolve_actor_identity(&json!({"name": "CampusActorController(Clone)", "bodyAsset": "mdl_chr_hski-cstm-0001_body"}), &chars, &presets),
            ActorIdentity {
                char_id: "hski".into(),
                display_name: "花海咲季".into(),
                object_name: "CampusActorController(Clone)".into(),
            }
        );
        assert_eq!(
            resolve_actor_identity(&json!({"name": "Actor_01", "preset": "custom-1"}), &chars, &presets),
            ActorIdentity {
                char_id: "ssmk".into(),
                display_name: "紫云清夏".into(),
                object_name: "Actor_01".into(),
            }
        );
        assert_eq!(
            resolve_actor_identity(&json!({"name": "藤田琴音"}), &chars, &presets),
            ActorIdentity {
                char_id: "fktn".into(),
                display_name: "藤田琴音".into(),
                object_name: String::new(),
            }
        );
        assert_eq!(
            resolve_actor_identity(&json!({"name": "星夜歌姬 PMX"}), &chars, &presets),
            ActorIdentity {
                char_id: String::new(),
                display_name: "星夜歌姬 PMX".into(),
                object_name: String::new(),
            }
        );
    }

    #[test]
    fn disambiguates_duplicate_actor_reference_labels_only_when_needed() {
        let ids = vec![
            ActorIdentity { char_id: "hski".into(), display_name: "花海咲季".into(), object_name: "hski | A".into() },
            ActorIdentity { char_id: "ssmk".into(), display_name: "紫云清夏".into(), object_name: "ssmk | B".into() },
            ActorIdentity { char_id: "hski".into(), display_name: "花海咲季".into(), object_name: "hski | C".into() },
        ];
        assert_eq!(
            reference_labels(&ids),
            vec!["与 #01 花海咲季 同位置", "与 紫云清夏 同位置", "与 #03 花海咲季 同位置"]
        );
    }
}

#[cfg(test)] mod yaw_tests {
    #[test] fn signed_yaw_wraps_and_preserves_equivalent_rotations(){
        for (input,expected) in [(0.0,0.0),(90.0,90.0),(270.0,-90.0),(180.0,-180.0),(-181.0,179.0),(360.0,0.0),(540.0,-180.0)] {assert!((super::signed_yaw(input)-expected).abs()<1e-9);}
    }
}
fn catalog_notice(value:&str)->String{if value.contains("not found master db file"){"游戏已连接，但人物数据库尚未就绪。请等待游戏完成加载后点击“重试目录”。".into()}else{value.to_owned()}}
fn actor_visibility<'a>(resources: &'a [Value], actor: &Value) -> Option<&'a Value> {
    resources.iter().find(|resource| resource["kind"] == 0 && resource["owner"] == actor["instance"])
}
#[derive(Clone, Debug, PartialEq, Eq)]
struct ActorIdentity {
    char_id: String,
    display_name: String,
    object_name: String,
}

fn asset_character_id(asset: &str) -> Option<&str> {
    let trimmed = asset.trim();
    if trimmed.is_empty() { return None; }
    let stripped = trimmed
        .strip_prefix("mdl_chr_")
        .or_else(|| trimmed.strip_prefix("chr_"))
        .unwrap_or(trimmed);
    let candidate = stripped.split(['-', '_', '|', ' ']).next().unwrap_or("").trim();
    if candidate.is_empty() { None } else { Some(candidate) }
}

fn find_character<'a>(chars: &'a [Value], token: &str) -> Option<&'a Value> {
    let t = token.trim();
    if t.is_empty() { return None; }
    chars.iter().find(|c| s(c, "id").eq_ignore_ascii_case(t) || s(c, "name") == t)
}

fn resolve_actor_identity(actor: &Value, chars: &[Value], presets: &[Value]) -> ActorIdentity {
    let raw_name = s(actor, "name").trim();
    let mut matched: Option<&Value> = None;
    let explicit = s(actor, "character");
    if !explicit.is_empty() {
        matched = find_character(chars, explicit);
    }
    if matched.is_none() {
        let preset_id = s(actor, "preset");
        if !preset_id.is_empty() {
            if let Some(p) = presets.iter().find(|p| s(p, "id") == preset_id) {
                matched = find_character(chars, s(p, "character"));
            }
        }
    }
    if matched.is_none() && !raw_name.is_empty() {
        matched = find_character(chars, raw_name);
    }
    if matched.is_none() {
        if let Some((prefix, _)) = raw_name.split_once('|') {
            matched = find_character(chars, prefix)
                .or_else(|| asset_character_id(prefix).and_then(|id| find_character(chars, id)));
        }
    }
    if matched.is_none() {
        for field in ["bodyAsset", "faceAsset", "hairAsset"] {
            if let Some(c) = asset_character_id(s(actor, field)).and_then(|id| find_character(chars, id)) {
                matched = Some(c);
                break;
            }
        }
    }
    if let Some(c) = matched {
        let char_id = s(c, "id").to_owned();
        let char_name = s(c, "name").trim();
        let display_name = if !char_name.is_empty() { char_name.to_owned() } else { raw_name.to_owned() };
        let object_name = if !raw_name.is_empty() && raw_name != display_name { raw_name.to_owned() } else { String::new() };
        ActorIdentity { char_id, display_name, object_name }
    } else {
        ActorIdentity { char_id: String::new(), display_name: raw_name.to_owned(), object_name: String::new() }
    }
}

fn reference_labels(identities: &[ActorIdentity]) -> Vec<String> {
    let mut counts: HashMap<&str, usize> = HashMap::new();
    for id in identities {
        *counts.entry(id.display_name.as_str()).or_insert(0) += 1;
    }
    identities.iter().enumerate().map(|(i, id)| {
        if counts.get(id.display_name.as_str()).copied().unwrap_or(0) > 1 {
            format!("与 #{:02} {} 同位置", i + 1, id.display_name)
        } else {
            format!("与 {} 同位置", id.display_name)
        }
    }).collect()
}

fn stage_markers(actors: &[Value], identities: &[ActorIdentity], selection: &str) -> Vec<StageMarker> {
    fn coordinate(actor: &Value, axis: usize) -> Option<f64> {
        actor["position"][axis].as_f64().filter(|v| v.is_finite())
    }
    let positioned: Vec<_> = actors.iter().enumerate().filter(|(_,a)|flag(a,"pose_supported")).filter_map(|(i,a)| Some(((i,a), coordinate(a,0)?, coordinate(a,2)?))).collect();
    let limit = positioned.iter().fold(2.5_f64, |limit, (_,x,z)| limit.max(x.abs()).max(z.abs()));
    positioned.into_iter().map(|((i,actor),x,z)| {
        let id=key(actor);
        let name=identities.get(i).map(|x| x.display_name.as_str()).unwrap_or_else(|| s(actor,"name"));
        StageMarker {
            key:id.clone().into(), name:name.into(),
            label:format!("{:02}", i+1).into(),
            x:(0.5+x/(2.0*limit)) as f32, z:(0.5+z/(2.0*limit)) as f32,
            selected:id==selection, ..Default::default()
        }
    }).collect()
}
fn model<T:Clone+'static>(xs:Vec<T>)->ModelRc<T>{Rc::new(VecModel::from(xs)).into()}
fn strings(xs:Vec<String>)->ModelRc<SharedString>{model(xs.into_iter().map(Into::into).collect())}
fn key(v:&Value)->String{format!("{}:{}:{}",v["scene"],v["kind"],v["instance"])}
fn image_key(snapshot:&Value,base:&str,request:&Value)->String {
    let names=legacy::icons::names(snapshot,request);
    let preset=if request["action"]=="load_thumbnail" {snapshot["presets"].as_array().into_iter().flatten().find(|p|p["id"]==request["preset_id"]).map(|p|format!("{}:{}:{}:{}:{}",s(p,"body"),s(p,"head"),s(p,"bodyAsset"),s(p,"faceAsset"),s(p,"hairAsset"))).unwrap_or_default()}else{String::new()};
    format!("{base}|{}|{}|{preset}",names.0,names.1)
}
fn initial_window_size(work_width:i32,work_height:i32,scale:f32)->(u32,u32) {
    let scale=if scale.is_finite()&&scale>0.0{scale}else{1.0};
    let available_width=(work_width-32).max(1) as f32;let available_height=(work_height-56).max(1) as f32;
    let fit=(available_width*0.94/(1320.0*scale)).min(available_height*0.94/(960.0*scale)).min(1.0);
    ((1320.0*scale*fit).round().max(1.0) as u32,(960.0*scale*fit).round().max(1.0) as u32)
}
// Native DPI is reliable only after winit creates the actual HWND. Applying a
// physical size before show() can turn 1320 logical pixels into 1320 physical
// pixels on a 150% desktop, leaving only 880 logical pixels for the layout.
fn apply_initial_window_size(window:&slint::Window)->bool {
    use slint::winit_030::{WinitWindowAccessor,winit::{dpi::PhysicalPosition,raw_window_handle::{HasWindowHandle,RawWindowHandle}}};
    #[repr(C)] #[derive(Default)] struct Rect{left:i32,top:i32,right:i32,bottom:i32}
    #[repr(C)] struct MonitorInfo{size:u32,monitor:Rect,work:Rect,flags:u32}
    #[link(name="user32")] extern "system" {
        fn MonitorFromWindow(hwnd:*mut std::ffi::c_void,flags:u32)->*mut std::ffi::c_void;
        fn GetMonitorInfoW(monitor:*mut std::ffi::c_void,info:*mut MonitorInfo)->i32;
        fn GetDpiForWindow(hwnd:*mut std::ffi::c_void)->u32;
    }
    let configuration=window.with_winit_window(|native| {
        let handle=native.window_handle().ok()?;
        let RawWindowHandle::Win32(handle)=handle.as_raw() else{return None;};
        let hwnd=handle.hwnd.get() as *mut std::ffi::c_void;
        let mut info=MonitorInfo{size:std::mem::size_of::<MonitorInfo>() as u32,monitor:Rect::default(),work:Rect::default(),flags:0};
        if unsafe{GetMonitorInfoW(MonitorFromWindow(hwnd,2),&mut info)}==0{return None;}
        let dpi=unsafe{GetDpiForWindow(hwnd)};
        let scale=if dpi>0{dpi as f32/96.0}else{native.scale_factor() as f32};
        let width=info.work.right-info.work.left;let height=info.work.bottom-info.work.top;
        let (w,h)=initial_window_size(width,height,scale);
        let outer=native.outer_size();let inner=native.inner_size();
        let frame_w=outer.width.saturating_sub(inner.width) as i32;let frame_h=outer.height.saturating_sub(inner.height) as i32;
        Some((w,h,info.work.left+((width-w as i32-frame_w)/2).max(0),info.work.top+((height-h as i32-frame_h)/2).max(0)))
    }).flatten();
    let Some((width,height,x,y))=configuration else{return false;};
    window.set_size(slint::PhysicalSize::new(width,height));
    window.with_winit_window(|native|native.set_outer_position(PhysicalPosition::new(x,y)));
    true
}
#[cfg(test)] mod window_sizing_tests {
    #[test] fn uses_work_area_and_respects_scaling(){assert_eq!(super::initial_window_size(1920,1080,1.0),(1320,960));for (sw,sh,dpi) in [(1024,768,1.5),(1920,1080,1.5),(2560,1440,1.25)] {let (w,h)=super::initial_window_size(sw,sh,dpi);assert!(w<=(sw-32) as u32&&h<=(sh-56) as u32);assert!((w as f64/h as f64-1.375).abs()<0.01);}assert_eq!(super::initial_window_size(3840,2160,1.0),(1320,960));}
    #[test] fn footer_tracks_latest_change_without_replaying_old_messages() {
        let mut state = super::State::default();
        let mut snapshot = serde_json::json!({"notice":"人物已加入","resource_status":"交接完成"});
        state.accept_snapshot(snapshot.clone());
        assert_eq!(state.footer_notice(), "交接完成");
        snapshot["notice"] = "人物已移除".into();
        state.accept_snapshot(snapshot.clone());
        assert_eq!(state.footer_notice(), "人物已移除");
        state.message = "保存成功".into();
        state.accept_snapshot(snapshot.clone());
        assert_eq!(state.footer_notice(), "保存成功");
        snapshot["prelive_catalog_status"] = "目录已刷新".into();
        state.accept_snapshot(snapshot.clone());
        assert_eq!(state.footer_notice(), "目录已刷新");
        snapshot["prelive_catalog_status"] = "".into();
        state.accept_snapshot(snapshot);
        assert!(state.footer_notice().is_empty());
    }
    #[test] fn explains_unavailable_game_database(){assert!(super::catalog_notice("not found master db file").contains("重试目录"));}
    #[test] fn high_dpi_startup_preserves_logical_size_when_space_allows(){assert_eq!(super::initial_window_size(2560,1600,1.5),(1980,1440));assert_eq!(super::initial_window_size(3840,2160,2.0),(2640,1920));}
}
fn image(b:Option<legacy::thumbnail::Bitmap>)->Image {
    let Some(b)=b else{return Image::default()};let mut rgba=b.bgra;
    for p in rgba.chunks_exact_mut(4){p.swap(0,2);}
    Image::from_rgba8(SharedPixelBuffer::<Rgba8Pixel>::clone_from_slice(&rgba,b.width,b.height))
}
#[derive(Clone,Default)] struct Pictures{body:Image,head:Image}
enum Work {Measure(u64,[String;3]),PrepareParts(Vec<String>),Reconnect,ReadCatalog,Command(Value),SaveNotes(std::path::PathBuf,BTreeMap<String,String>)}
enum Event {Measured(u64,[String;3],Result<i32,String>),CatalogProgress(String),PartsFinished(String),IconsUpdated(legacy::icons::Cache),Snapshot(Value),Picture(String,Option<legacy::thumbnail::Bitmap>,Option<legacy::thumbnail::Bitmap>),CatalogRead(Result<String,String>),PresetWriteFailed(String),NotesSaved(Result<(),String>),Probe(String),RetryFailed(String),Connected,Disconnected}

fn offline_snapshot(game: Option<&std::path::Path>) -> Value {
    let mut snapshot = json!({"status":"等待游戏和 GakuActors 插件","runtime":false});
    if let Some(game) = game {
        match offline_presets::load(game) {
            Ok(presets) => {
                snapshot["presets"] = presets.into();
                snapshot["writable"] = true.into();
            }
            Err(error) => snapshot["store_notice"] = error.into(),
        }
    }
    snapshot
}

// Show the exact saved ID even when the costume has a translated name.
fn preset_part_detail(snapshot: &Value, group: &str, label: &str, id: &str) -> String {
    let name = snapshot[group].as_array()
        .and_then(|parts| parts.iter().find(|part| s(part, "id") == id))
        .map_or("", |part| s(part, "name"));
    if name.is_empty() || name == id {
        format!("{label}：{id}")
    } else {
        format!("{label}：{name}\n{id}")
    }
}

// One pipe owner. Commands are drained before thumbnail work; memory and queues
// are bounded. No UI callback performs I/O or decodes images.
fn worker(mut client:Option<legacy::pipe::Client>,rx:mpsc::Receiver<Work>,tx:mpsc::SyncSender<Event>,pictures:PictureQueue){
    let mut commands=VecDeque::new();let mut pending:Option<(String,String,Instant,(String,String))>=None;
    let mut previous=Value::Null;let mut reconnect_requested=false;let mut manual_retry=false;let mut retry_at=Instant::now();let mut probe_notice=String::new();let mut reader=None;let mut reader_failed=false;
    let game=legacy::music::game_root().ok();
    let mut icon_cache = game.as_deref().map(legacy::icons::Cache::load).unwrap_or_default();
    let mut snapshot=offline_snapshot(game.as_deref());let mut catalog=game.as_deref().map(offline_catalog::load).unwrap_or(Value::Null);let mut saved_revision=0;let mut saved_shape=(0usize,0usize);let mut saved_at=Instant::now()-Duration::from_secs(3);
    if client.is_some(){let _=tx.send(Event::Connected);}
    let mut models=game.as_deref().and_then(model_parts::Catalog::cached).unwrap_or_default();
    if models.data["parts"].is_object() {
        previous=models.merge(&snapshot,&catalog);
        if tx.send(Event::Snapshot(previous.clone())).is_err(){return;}
    }
    let (model_tx,model_rx)=mpsc::sync_channel::<Vec<String>>(2);
    let (result_tx,result_rx)=mpsc::channel();
    if let Some(root)=game.clone(){
        std::thread::spawn(move||{
            for selection in std::iter::once(Vec::new()).chain(model_rx) {
                let result=model_parts::scan(&root,&selection,None);
                if result_tx.send((!selection.is_empty(),result)).is_err(){break}
            }
        });
    }
    let (refresh_tx, refresh_rx) = mpsc::channel();
    let (catalog_tx, catalog_rx) = mpsc::channel();
    if let Some(game) = game.clone() {
        let events=tx.clone();
        std::thread::spawn(move || {
            use offline_catalog::Refresh;
            offline_catalog::watch(&game, refresh_rx, |cause| {
                let manual = cause == Refresh::Manual;
                let progress=|msg|{if manual{let _=events.try_send(Event::CatalogProgress(msg));}};
                let result=(|| -> Result<_,String>{
                    let start=offline_catalog::latest_manifest(&game);
                    let (catalog,cache,mut status)=if cause == Refresh::Images {
                        offline_catalog::read_ready(&game,start.as_deref().unwrap_or_default(),false,&progress,false)?
                    }else{
                        offline_catalog::refresh_mode(&game,manual,&progress)?
                    };
                    let verified=if manual{
                        progress("正在读取模型依赖…".into());
                        let data=model_parts::scan(&game,&[],Some(&progress))?;
                        if start.as_deref()!=data["stamp"].as_str(){return Err("扫描期间清单已更新，请重试".into())}
                        status=format!("本地校验完成 · {status} · 已缓存模型 {}/{} · 损坏文件 {}",
                            data["ready"],data["parts"].as_object().map_or(0,|x|x.len()),data["damaged"]);
                        Some(data)
                    }else if cause == Refresh::Manifest {
                        // Empty selection only reads model availability and recent additions.
                        Some(model_parts::scan(&game,&[],None)?)
                    }else{None};
                    if start != offline_catalog::latest_manifest(&game) {return Err("扫描期间清单已更新，请重试".into())}
                    Ok((catalog,cache,status,verified))
                })();
                let ok = result.is_ok();
                let _ = catalog_tx.send((cause, result));
                ok
            });
        });
    }
    loop {
        if client.is_none()&&Instant::now()>=retry_at {
            let result=game.as_deref().ok_or_else(||std::io::Error::new(std::io::ErrorKind::NotFound,"未配置游戏目录；资源库与导出仍可使用")).and_then(legacy::pipe::Client::connect_game);
            retry_at=Instant::now()+Duration::from_secs(2);
            match result {Ok(value)=>{client=Some(value);commands.push_front(json!({"version":1,"action":"reload"}));manual_retry=false;probe_notice.clear();previous=Value::Null;let _=tx.send(Event::Connected);},
                Err(error)=>{let notice=error.to_string();if notice!=probe_notice&&tx.try_send(Event::Probe(notice.clone())).is_ok(){probe_notice=notice.clone();}if manual_retry{manual_retry=false;let _=tx.send(Event::RetryFailed(notice));}}
            }
        }
        for (explicit,result) in result_rx.try_iter(){
            match result {
                Ok(data)=>{
                    if game.as_deref().and_then(offline_catalog::latest_manifest).as_deref()!=data["stamp"].as_str(){
                        if explicit{let _=tx.send(Event::PartsFinished("资源清单已更新，请重新选择模型".into()));}
                        continue;
                    }
                    let message=format!("所选模型及依赖已校验，共 {} 个，本次下载 {} 个",data["total"],data["count"]);
                    models.replace(data);
                    if explicit{let _=tx.send(Event::PartsFinished(message));}
                }
                Err(e)=>{let _=tx.send(Event::PartsFinished(format!("模型资源处理失败：{e}")));}
            }
        }
        for (cause, result) in catalog_rx.try_iter() {
            let manual = cause == offline_catalog::Refresh::Manual;
            match result {
                Ok((updated, cache, status,verified)) => {
                    if let Some(data)=verified{models.replace(data);}
                    catalog = updated;
                    icon_cache = cache;
                    if cause != offline_catalog::Refresh::Images {
                        reader = None;
                        reader_failed = false;
                    }
                    let visible = models.merge(&snapshot, &catalog);
                    let _ = tx.send(Event::IconsUpdated(icon_cache.clone()));
                    let _ = tx.send(Event::Snapshot(visible.clone()));
                    previous = visible;
                    if manual { let _ = tx.send(Event::CatalogRead(Ok(status))); }
                }
                Err(error) => {
                    if manual { let _ = tx.send(Event::CatalogRead(Err(error))); }
                }
            }
        }
        let first=if commands.len()>16 {Err(mpsc::RecvTimeoutError::Timeout)}else{rx.recv_timeout(if pending.is_some(){Duration::from_millis(80)}else if !commands.is_empty()||!pictures.lock().unwrap().is_empty(){Duration::from_millis(5)}else{Duration::from_millis(50)})};
        let mut incoming=Vec::new();match first {Ok(w)=>incoming.push(w),Err(mpsc::RecvTimeoutError::Disconnected)=>break,Err(_)=>{}}
        if commands.len()<=16 {incoming.extend(rx.try_iter().take(64));}
        for w in incoming {match w {
            Work::Reconnect=>{reconnect_requested=true;},
            Work::Measure(ticket,selection)=>{
                let events=tx.clone();
                let root=game.clone();
                std::thread::spawn(move||{
                    let result=root.as_deref().ok_or_else(||"未配置游戏目录".to_string())
                        .and_then(|path|model_parts::measure(path,&selection));
                    let _=events.send(Event::Measured(ticket,selection,result));
                });
            }
            Work::PrepareParts(names)=>{
                if game.is_none()||model_tx.try_send(names).is_err(){let _=tx.send(Event::PartsFinished("未配置游戏目录或下载队列忙，请重试".into()));}
            },
            Work::ReadCatalog=>{
                if refresh_tx.send(true).is_err() {
                    let _ = tx.send(Event::CatalogRead(Err("未配置游戏安装目录。".into())));
                }
            },
            Work::SaveNotes(path,notes)=>{let result=scene_tree::save_notes(&path,&notes).map_err(|e|e.to_string());let _=tx.send(Event::NotesSaved(result));},
            Work::Command(v)=>{
                if commands.back().is_some_and(|p:&Value| face_tuning::replaces(p,&v) ||
                    ((v["action"]=="move"||v["action"]=="set_yaw")&&p["action"]==v["action"]&&p["instance"]==v["instance"])){
                    commands.pop_back();
                }
                commands.push_back(v);
            },
        }}
        if reconnect_requested&&commands.is_empty()&&pending.is_none(){reconnect_requested=false;manual_retry=true;client=None;probe_notice.clear();retry_at=Instant::now();snapshot=offline_snapshot(game.as_deref());previous=Value::Null;let _=tx.send(Event::Disconnected);continue;}
        if pending.as_ref().is_some_and(|p|p.2.elapsed()>Duration::from_secs(5)){if let Some(p)=pending.take(){let _=tx.send(Event::Picture(p.0,None,None));}}
        // Copy one job while holding the lock. File and pipe I/O happen after releasing it.
        let next_picture=if commands.is_empty() && pending.is_none(){
            pictures.lock().unwrap().pop_front()
        }else{None};
        let request=if let Some(v)=commands.pop_front(){v}else if pending.is_some(){json!({"version":1,"action":"thumbnail_status"})}else if let Some((k,v))=next_picture{
            let visible=models.merge(&snapshot,&catalog);let names=legacy::icons::names(&visible,&v);
            let mut body=icon_cache.read(&names.0).ok();
            let mut head=icon_cache.read(&names.1).ok();
            let complete=(names.0.is_empty() || body.is_some()) && (names.1.is_empty() || head.is_some());
            let preview=if v["kind"]=="head"{"heads"}else{"bodies"};
            let supplemental=v["action"]=="load_part_thumbnail" && visible[preview].as_array().into_iter().flatten().any(|r|r["id"]==v["part_id"]&&r["provisional"]==true);
            if complete || supplemental || !flag(&snapshot,"admitted") {
                if !complete {
                    let mut status=String::new();
                    legacy::icons::fill(&mut body,&names.0,&mut status,&mut reader,&mut reader_failed);
                    legacy::icons::fill(&mut head,&names.1,&mut status,&mut reader,&mut reader_failed);
                }
                let _=tx.send(Event::Picture(k,body.map(|x|x.fit(192,192)),head.map(|x|x.fit(192,192))));
                continue;
            }
            let wire=if v["action"]=="load_thumbnail"{s(&v,"preset_id").to_owned()}else{format!("part:{}:{}",s(&v,"kind"),s(&v,"part_id"))};pending=Some((k,wire,Instant::now(),names));v
        }else{json!({"version":1,"action":"snapshot"})};
        let Some(pipe)=client.as_mut() else {
            if matches!(request["action"].as_str(), Some("save_preset" | "delete_preset")) {
                let result = game.as_deref().ok_or_else(|| "未配置游戏安装目录。".to_owned())
                    .and_then(|game| offline_presets::update(game, &request));
                match result {
                    Ok(presets) => {
                        snapshot["presets"] = presets.into();
                        snapshot["writable"] = true.into();
                        snapshot["store_notice"] = if request["action"] == "delete_preset" {"预设已删除。"} else {"预设已保存"}.into();
                    }
                    Err(error) => { let _ = tx.send(Event::PresetWriteFailed(error)); }
                }
            }
            let visible=models.merge(&snapshot,&catalog);if visible!=previous&&tx.try_send(Event::Snapshot(visible.clone())).is_ok(){previous=visible;}continue;
        };
        let mut reply=match pipe.request(&request){Ok(v)=>v,Err(_)=>{client=None;pending=None;commands.clear();snapshot=offline_snapshot(game.as_deref());previous=Value::Null;let _=tx.send(Event::Disconnected);continue;}};
        if let Some(v)=reply.get("snapshot"){snapshot=v.clone();let rev=snapshot["catalog_revision"].as_u64().unwrap_or(0);let shape=(snapshot["resources"].as_array().map_or(0,|v|v.len()),snapshot["models"].as_array().map_or(0,|v|v.len()));if rev>0&&(rev!=saved_revision||(shape!=saved_shape&&saved_at.elapsed()>=Duration::from_secs(3))){if let Some(game)=game.as_deref(){offline_catalog::save(game,&snapshot);catalog=offline_catalog::load(game);}saved_revision=rev;saved_shape=shape;saved_at=Instant::now();}}
        if matches!(request["action"].as_str(),Some("load_thumbnail"|"load_part_thumbnail"))&&reply["accepted"]!=true {
            if let Some(p)=pending.take(){let _=tx.send(Event::Picture(p.0,None,None));}
        }
        if let Some(t)=reply.get("thumbnail") {
            if pending.as_ref().is_some_and(|p|p.1==s(t,"id"))&&s(t,"status")!="读取中"&&s(t,"head_status")!="读取中" {
                if let Some(p)=pending.take(){
                    let mut a=icon_cache.read(&p.3.0).ok().or_else(||legacy::thumbnail::decode(s(t,"data")).ok());
                    let mut b=icon_cache.read(&p.3.1).ok().or_else(||legacy::thumbnail::decode(s(t,"head_data")).ok());
                    let mut status=String::new();
                    legacy::icons::fill(&mut a,&p.3.0,&mut status,&mut reader,&mut reader_failed);legacy::icons::fill(&mut b,&p.3.1,&mut status,&mut reader,&mut reader_failed);
                    let _=tx.send(Event::Picture(p.0,a.map(|x|x.fit(192,192)),b.map(|x|x.fit(192,192))));
                }
            }
        }
        if reply["accepted"]==false&&request["action"]=="face_tune"{snapshot["face_rejected"]=request["serial"].clone();}
        if reply["accepted"]==false&&!matches!(request["action"].as_str(),Some("thumbnail_status"|"load_thumbnail"|"load_part_thumbnail")){snapshot["notice"]="操作未通过游戏插件校验，请刷新后重试。".into();}
        if let Some(map)=reply.as_object_mut(){map.remove("thumbnail");}
        let visible=models.merge(&snapshot,&catalog);if visible!=previous {if tx.try_send(Event::Snapshot(visible.clone())).is_ok(){previous=visible;}}
    }
}

// The checkbox expresses the requested state directly, independent of any
// older snapshot still in flight. Locked resources never produce a command.
fn visibility_request(r:&Value,hidden:bool)->Option<Value>{
    if flag(r,"locked"){return None;}
    Some(json!({"action":"hide_resource","scene":r["scene"],"instance":r["instance"],"kind":r["kind"],"generation":r["generation"],"hidden":hidden}))
}
#[cfg(test)] mod visibility_tests {
    use super::*;
    #[test] fn checkbox_state_is_sent_explicitly_and_locked_nodes_are_rejected(){
        let mut r=json!({"scene":4,"instance":5,"kind":1,"generation":7,"hidden":false,"locked":false});
        assert_eq!(visibility_request(&r,true).unwrap(),json!({"action":"hide_resource","scene":4,"instance":5,"kind":1,"generation":7,"hidden":true}));
        assert_eq!(visibility_request(&r,false).unwrap()["hidden"],false);
        r["locked"]=true.into();assert!(visibility_request(&r,true).is_none());assert!(visibility_request(&r,false).is_none());
    }
}
#[derive(Default)]
struct State {
    face_preview: face_tuning::Preview,
    measure_ticket:u64,
    latest_notice:Option<&'static str>,
    snapshot:Value,tx:Option<mpsc::SyncSender<Work>>,connected:bool,connection_detail:String,character:String,preset:String,actor:String,resource:String,
    body:String,head:String,edit_id:String,raw:[Vec<people_catalog::RawChoice>;3],cache:HashMap<String,Pictures>,lru:VecDeque<String>,requested:HashSet<String>,
    list_icons:legacy::icons::Cache,picture_queue:PictureQueue,
    portraits:Option<HashMap<String,Image>>,
    visible_pictures:VecDeque<(String,Value)>,picture_retry:HashMap<String,Instant>,
    tree_rows:Vec<scene_tree::TreeRow>,collapsed:HashSet<String>,notes:BTreeMap<String,String>,notes_path:Option<std::path::PathBuf>,notes_error:bool,yaw_dirty:bool,
    part_people:Vec<(String,String)>,part_filter:[String;2],
    scan_progress:String,
    cards:external::CardHistory,
    pages:[usize;3],catalog_scan:bool,game_configured:bool,reference:i64,confirm:Option<Value>,undo:Option<Value>,save:Option<(Value,Instant)>,message:String,pose_dirty:bool,reset:Option<(i64,u64)>,reset_yaw:Option<(i64,u64)>,
    version_tx:Option<mpsc::Sender<(bool,version_check::VersionOutcome)>>,version_checking:bool,release_url:String,
}
impl State {
    // Snapshots have no event timestamps. For simultaneous changes prefer
    // direct operation feedback over background catalog progress.
    fn accept_snapshot(&mut self, next: Value) {
        let changed = ["store_notice", "resource_status", "notice", "resource_catalog_notice", "prelive_catalog_status"]
            .into_iter().find(|&k| !s(&next,k).trim().is_empty() && s(&next,k) != s(&self.snapshot,k));
        if let Some(key) = changed {
            self.latest_notice = Some(key);
            self.message.clear();
        } else if self.latest_notice.is_some_and(|k| s(&next,k).trim().is_empty()) {
            self.latest_notice = None;
        }
        self.snapshot = next;
    }
    fn footer_notice(&self) -> String {
        if self.catalog_scan && !self.scan_progress.is_empty(){return self.scan_progress.clone();}
        if !self.message.is_empty() { return self.message.clone(); }
        match self.latest_notice {
            Some("prelive_catalog_status") => catalog_notice(s(&self.snapshot,"prelive_catalog_status")),
            Some(key) => s(&self.snapshot,key).to_owned(),
            None => String::new(),
        }
    }
    fn send(&mut self,mut v:Value){if !self.connected&&!matches!(v["action"].as_str(),Some("save_preset"|"delete_preset")){return;}v["version"]=1.into();if let Some(tx)=&self.tx {if tx.try_send(Work::Command(v)).is_err(){self.message="操作队列忙，请稍后重试。".into();}}else{self.message="游戏插件未连接。".into();}}
    fn image_key(&self, base: &str, request: &Value) -> String {
        let names = legacy::icons::names(&self.snapshot, request);
        format!("{}|{}|{}", image_key(&self.snapshot, base, request),
            self.list_icons.source_digest(&names.0), self.list_icons.source_digest(&names.1))
    }

    fn request(&mut self, key:String, request:Value) {
        if self.cache.contains_key(&key) {
            self.lru.retain(|item| item != &key);
            self.lru.push_back(key);
            return;
        }
        let (body, head) = legacy::icons::names(&self.snapshot, &request);
        if body.is_empty() && head.is_empty() && !flag(&self.snapshot, "admitted") { return; }
        let load = |name: &str| self.list_icons.list_pixels(name).map(|(width, height, rgba)| {
            Image::from_rgba8(SharedPixelBuffer::<Rgba8Pixel>::clone_from_slice(&rgba, width, height))
        });
        let (body_image, head_image) = (load(&body), load(&head));
        let complete = (body.is_empty() || body_image.is_some())
            && (head.is_empty() || head_image.is_some());
        if complete && (body_image.is_some() || head_image.is_some()) {
            self.store_picture(key, Pictures {
                body: body_image.unwrap_or_default(),
                head: head_image.unwrap_or_default(),
            });
        } else if !self.picture_retry.contains_key(&key) && self.requested.insert(key.clone()) {
            self.visible_pictures.push_back((key, request));
        }
    }

    fn store_picture(&mut self, key: String, picture: Pictures) {
        if !self.cache.contains_key(&key) && self.cache.len() >= CACHE {
            if let Some(old) = self.lru.pop_front() {
                self.cache.remove(&old);
            }
        }
        self.lru.retain(|item| item != &key);
        self.lru.push_back(key.clone());
        self.cache.insert(key, picture);
    }

    fn picture(&mut self, key:String, body:Option<legacy::thumbnail::Bitmap>, head:Option<legacy::thumbnail::Bitmap>){
        if body.is_none() && head.is_none() {
            self.picture_retry.insert(key, Instant::now() + PICTURE_RETRY);
        } else {
            self.store_picture(key, Pictures { body: image(body), head: image(head) });
        }
    }
    fn entry(&mut self,v:&Value,kind:&str,selected:&str)->Entry{
        let id=s(v,"id");let k=if kind=="preset"{format!("preset:{id}")}else{format!("part:{kind}:{id}")};
        let request=if kind=="preset"{json!({"version":1,"action":"load_thumbnail","preset_id":id})}else{json!({"version":1,"action":"load_part_thumbnail","kind":kind,"part_id":id})};let k=self.image_key(&k,&request);self.request(k.clone(),request);
        let p=self.cache.get(&k).cloned().unwrap_or_default();let body=if kind=="head"{p.head.clone()}else{p.body.clone()};
        Entry{key:id.into(),label:s(v,"name").into(),tags:if kind=="preset"{if flag(v,"builtin"){"内置".into()}else{"自定义".into()}}else{"".into()},detail:if kind=="preset"{if flag(v,"builtin"){"系统预设".into()}else{"自定义预设".into()}}else{
            let tag=if flag(v,"missing_model"){"缺少模型"}else if v["downloaded"]==true{"已下载"}else if v["downloaded"]==false{"未下载"}else{""};
            format!("{} {}",s(v,"id"),tag).into()
        },selected:id==selected,body_ready:body.size().width>0,head_ready:p.head.size().width>0,body,head:p.head,..Default::default()}
    }
    fn part_rows(&self,ui:&Manager,kind:&str)->Vec<Value>{rows(&self.snapshot,kind).into_iter().filter(|v|ui.get_cross()||s(v,"character")==self.character).collect()}
    fn update_part_people(&mut self, ui: &Manager, characters: &[Value]) {
        let mut people = vec![(String::new(), "全部人物".to_owned())];
        people.extend(characters.iter().filter_map(|row| {
            let id = s(row, "id");
            if id.is_empty() { return None; }
            let name = s(row, "name");
            Some((id.to_owned(), if name.is_empty() { id } else { name }.to_owned()))
        }));
        if people != self.part_people {
            ui.set_part_people(strings(people.iter().map(|(_, name)| name.clone()).collect()));
            self.part_people = people;
        }
        let mut indices = [0; 2];
        for (index, filter) in indices.iter_mut().zip(&mut self.part_filter) {
            if let Some(position) = self.part_people.iter().position(|(id, _)| id == filter) {
                *index = position as i32;
            } else {
                filter.clear();
            }
        }
        ui.set_body_person_index(indices[0]);
        ui.set_head_person_index(indices[1]);
    }

    fn render_part_galleries(&mut self, ui: &Manager, bodies: &[Value], heads: &[Value]) {
        for (index, kind, rows) in [(0, "body", bodies), (1, "head", heads)] {
            let rows: Vec<_> = rows.iter().filter(|row| {
                model_parts::matches(row,ui.get_model_filter()) && (!ui.get_cross() || self.part_filter[index].is_empty()
                    || s(row, "character") == self.part_filter[index])
            }).cloned().collect();
            let page = index + 1;
            let visible = self.paged(&rows, page);
            let selected = if index == 0 { self.body.clone() } else { self.head.clone() };
            let entries = model(visible.iter().map(|row| self.entry(row, kind, &selected)).collect());
            let pager = self.pager(rows.len(), page).into();
            if index == 0 {
                ui.set_bodies(entries);
                ui.set_body_pager(pager);
            } else {
                ui.set_heads(entries);
                ui.set_head_pager(pager);
            }
        }
    }
    fn actor_value(&self)->Option<Value>{rows(&self.snapshot,"actors").into_iter().find(|v|key(v)==self.actor)}
    fn resource_value(&self)->Option<Value>{scene_tree::separated_resources(&rows(&self.snapshot,"scene_resources")).into_iter().find(|v|key(v)==self.resource)}
    fn position(&self,ui:&Manager,a:&Value){let p=&a["position"];let x=p[0].as_f64().unwrap_or(0.0);let y=p[1].as_f64().unwrap_or(0.0);let z=p[2].as_f64().unwrap_or(0.0);ui.set_x_value(format!("{x:.2}").into());ui.set_y_value(format!("{y:.2}").into());ui.set_z_value(format!("{z:.2}").into());ui.set_x_pos(x as f32);ui.set_y_pos(y as f32);ui.set_z_pos(z as f32);}
    fn resolve_preset_save(&mut self, ui: &Manager) {
        let Some((wanted, since)) = &self.save else { return; };
        let saved = self.snapshot["presets"].as_array().into_iter().flatten().any(|row| {
            ["id", "name", "character", "body", "head", "bodyAsset", "faceAsset", "hairAsset", "factory"]
                .iter().all(|key| s(row, key) == s(wanted, key))
                && row["headPermille"].as_i64().unwrap_or(1000)==wanted["headPermille"].as_i64().unwrap_or(1000)
        });
        if saved {
            self.preset = s(wanted, "id").to_owned();
            ui.set_page(0);
            self.save = None;
            self.message = "预设已保存".into();
        } else if since.elapsed() > Duration::from_secs(8) {
            self.save = None;
            self.message = "未确认保存成功，请检查存储状态后重试。".into();
        }
    }

    fn render(&mut self,ui:&Manager){
        self.resolve_preset_save(ui);
        self.requested.clear();
        self.visible_pictures.clear();
        let admitted=self.connected&&flag(&self.snapshot,"admitted");let ready=admitted&&!flag(&self.snapshot,"busy")&&!flag(&self.snapshot,"playing")&&!flag(&self.snapshot,"faulted");
        ui.set_live_pause_available(flag(&self.snapshot,"live_pause_available"));ui.set_live_paused(flag(&self.snapshot,"live_paused"));ui.set_live_pause_owned(flag(&self.snapshot,"live_pause_owned"));ui.set_in_live(flag(&self.snapshot,"in_live"));ui.set_live_pause_status(s(&self.snapshot,"live_pause_status").into());
        ui.set_admitted(admitted);ui.set_ready(ready);ui.set_writable(flag(&self.snapshot,"writable"));ui.set_creation(self.connected&&flag(&self.snapshot,"creation_enabled"));ui.set_resource_enabled(flag(&self.snapshot,"resource_enabled"));ui.set_motion_present(flag(&self.snapshot,"motion_conflict")||flag(&self.snapshot,"motion_handoff_available")||flag(&self.snapshot,"motion_handoff_requested"));ui.set_resource_pending(flag(&self.snapshot,"resource_enable_pending"));ui.set_camera_active(flag(&self.snapshot,"free_camera_active"));
        let issue=flag(&self.snapshot,"faulted")||flag(&self.snapshot,"busy")||!flag(&self.snapshot,"runtime")||s(&self.snapshot,"prelive_catalog_status").contains("失败")||self.message.contains("未被接受")||self.message.contains("尚未完成")||self.catalog_scan;
        ui.set_connection_state(if !self.connected{0}else if issue{1}else{2});
        let catalog_failed=s(&self.snapshot,"prelive_catalog_status").contains("失败");ui.set_catalog_failed(self.connected&&catalog_failed);
        ui.set_connection_label(if !self.connected{self.connection_detail.clone().into()}else if catalog_failed{"已连接 · 目录异常".into()}else if issue{"已连接 · 等待就绪".into()}else{"游戏已连接".into()});
        let can_read_game=self.connected&&flag(&self.snapshot,"runtime")&&!flag(&self.snapshot,"busy");
        ui.set_scanning_catalog(self.catalog_scan);ui.set_can_scan_catalog(!self.catalog_scan && !ui.get_parts_busy() && if self.connected {can_read_game} else {self.tx.is_some()&&self.game_configured});
        ui.set_can_scan_resources(can_read_game);
        ui.set_scene_scan_status(s(&self.snapshot,"resource_status").into());
        ui.set_status(if !self.connected{self.connection_detail.clone().into()}else if flag(&self.snapshot,"offline_catalog"){if flag(&self.snapshot,"offline_provisional"){"正在浏览游戏安装目录中的人物图标".into()}else{"正在浏览本地人物目录；场景操作需进入拍摄或 Live".into()}}else{s(&self.snapshot,"status").into()});ui.set_notice(self.footer_notice().into());
        let mut chars=rows(&self.snapshot,"characters");
        let portraits=self.portraits.get_or_insert_with(||self.list_icons.portraits());
        if !chars.is_empty(){
            let mut extra:Vec<_>=portraits.keys().filter(|id|!chars.iter().any(|row|s(row,"id")==id.as_str())).collect();
            extra.sort();
            for id in extra{chars.push(json!({"id":id,"name":format!("{id} · 仅头像"),"portrait_only":true}));}
        }
        if !chars.iter().any(|v|s(v,"id")==self.character){self.character=chars.first().map(|v|s(v,"id").to_owned()).unwrap_or_default();}
        ui.set_character_count(chars.len().min(i32::MAX as usize) as i32);
        ui.set_character_name(chars.iter().find(|v| s(v,"id")==self.character).map(|v| s(v,"name")).unwrap_or_default().into());
        ui.set_scene_name(s(&self.snapshot,"active_scene_name").into());
        let counts=people_catalog::counts(&self.snapshot);let query=ui.get_search().to_lowercase();let all_presets:Vec<_>=rows(&self.snapshot,"presets").into_iter().filter(|v|s(v,"character")==self.character).collect();
        ui.set_portrait_only(chars.iter().any(|v|s(v,"id")==self.character&&v["portrait_only"]==true));
        let portraits = self.portraits.as_ref().unwrap();
        let directory:Vec<Entry>=chars.iter().filter(|v|s(v,"name").to_lowercase().contains(&query)||s(v,"id").contains(&query)).map(|v|Entry{head:portraits.get(s(v,"id")).cloned().unwrap_or_default(),head_ready:portraits.contains_key(s(v,"id")),key:s(v,"id").into(),label:s(v,"name").into(),detail:{let empty=people_catalog::Counts::default();let c=counts.get(s(v,"id")).unwrap_or(&empty);format!("身体 {} · 头部组合 {}\n脸部 {} · 发型 {}",c.bodies,c.heads,c.faces,c.hairs).into()},body_count:counts.get(s(v,"id")).map_or(0,|c|c.bodies.min(i32::MAX as usize) as i32),head_count:counts.get(s(v,"id")).map_or(0,|c|c.heads.min(i32::MAX as usize) as i32),face_count:counts.get(s(v,"id")).map_or(0,|c|c.faces.min(i32::MAX as usize) as i32),hair_count:counts.get(s(v,"id")).map_or(0,|c|c.hairs.min(i32::MAX as usize) as i32),selected:s(v,"id")==self.character,..Default::default()}).collect();
        let index=directory.iter().position(|e|e.selected);
        ui.set_directory_index(index.map_or(-1,|i|i as i32));
        ui.set_characters(model(directory));
        let page=ui.get_page();
        let preset_filter=if page==0 {ui.get_preset_filter()} else {0};
        let preset_query=if page==0 {ui.get_preset_search().trim().to_lowercase()} else {String::new()};
        let presets:Vec<_>=all_presets.iter().filter(|v|{
            let kind_ok=match preset_filter {1=>flag(v,"builtin"),2=>!flag(v,"builtin"),_=>true};
            let text_ok=preset_query.is_empty()
                || s(v,"name").to_lowercase().contains(&preset_query)
                || s(v,"id").to_lowercase().contains(&preset_query)
                || s(v,"body").to_lowercase().contains(&preset_query)
                || s(v,"head").to_lowercase().contains(&preset_query);
            kind_ok && text_ok
        }).cloned().collect();
        if !presets.iter().any(|v|s(v,"id")==self.preset){self.preset=presets.first().map(|v|s(v,"id").to_owned()).unwrap_or_default();}
        ui.set_body_placeholder("暂无图片".into());ui.set_head_placeholder("暂无图片".into());let current=presets.iter().find(|v|s(v,"id")==self.preset).cloned();let mut pictures=Pictures::default();
        ui.set_can_undo(self.undo.as_ref().is_some_and(|p|!rows(&self.snapshot,"presets").iter().any(|v|s(v,"id")==s(p,"id")))&&flag(&self.snapshot,"writable"));
        ui.set_selection("".into());ui.set_actor_selection("".into());ui.set_actor_object_name("".into());ui.set_detail("".into());ui.set_can_delete(false);ui.set_can_hide(false);ui.set_actor_owned(false);ui.set_pose_supported(false);
        if page==0 || page==5 {
            let xs=self.paged(&presets,0);let selected=self.preset.clone();ui.set_presets(model(xs.iter().map(|v|self.entry(v,"preset",&selected)).collect()));
            ui.set_preset_pager(self.pager(presets.len(),0).into());
            ui.set_preset_count(presets.len() as i32);
            ui.set_preset_total(all_presets.len() as i32);
            ui.set_builtin_preset(current.as_ref().is_some_and(|p|flag(p,"builtin")));
            ui.set_preset_paged(presets.len()>PAGE);
            if let Some(p)=current {let req=json!({"version":1,"action":"load_thumbnail","preset_id":self.preset});let k=self.image_key(&format!("preset:{}",self.preset),&req);self.request(k.clone(),req);pictures=self.cache.get(&k).cloned().unwrap_or_default();ui.set_selection(s(&p,"name").into());let detail=if !s(&p,"bodyAsset").is_empty(){format!("身体：{}\n脸部：{}\n头发：{}",s(&p,"bodyAsset"),s(&p,"faceAsset"),s(&p,"hairAsset"))}else if !s(&p,"factory").is_empty(){format!("人物模型：{}",s(&p,"name"))}else{format!("{}\n{}",
                    preset_part_detail(&self.snapshot,"bodies","身体",s(&p,"body")),
                    preset_part_detail(&self.snapshot,"heads","头部",s(&p,"head")))};let size=p["headPermille"].as_i64().unwrap_or(1000);
                ui.set_detail(if size==1000{detail}else{format!("{detail}\n头部大小 {:.1}%",size as f32/10.0)}.into());ui.set_can_delete(!flag(&p,"builtin")&&flag(&self.snapshot,"writable"));}
        }
        let all_snapshot_presets=rows(&self.snapshot,"presets");
        let actors=rows(&self.snapshot,"actors");
        let actor_identities:Vec<ActorIdentity>=actors.iter().map(|a| resolve_actor_identity(a,&chars,&all_snapshot_presets)).collect();
        ui.set_references(strings(reference_labels(&actor_identities)));let ri=actors.iter().position(|a|a["instance"].as_i64()==Some(self.reference)).or(if actors.is_empty(){None}else{Some(0)});self.reference=ri.and_then(|i|actors[i]["instance"].as_i64()).unwrap_or(0);ui.set_reference_index(ri.map(|i|i as i32).unwrap_or(-1));
        if page==5 {
            ui.set_ext_presets(strings(all_snapshot_presets.iter().map(|p|s(p,"name").to_owned()).collect()));
            let carrier_idx=all_snapshot_presets.iter().position(|p|s(p,"id")==self.preset)
                .or_else(||(!all_snapshot_presets.is_empty()).then_some(0));
            if let Some(i)=carrier_idx {
                if self.preset.is_empty() {
                    self.preset=s(&all_snapshot_presets[i],"id").to_owned();
                    self.character=s(&all_snapshot_presets[i],"character").to_owned();
                }
                ui.set_ext_preset(i as i32);
                ui.set_ext_carrier_name(s(&all_snapshot_presets[i],"name").into());
            } else {
                ui.set_ext_preset(-1);
                ui.set_ext_carrier_name("".into());
            }
        }

        if page==4 {
            if ui.get_raw_mode(){self.raw_choices(ui);}
            let bodies=self.part_rows(ui,"bodies");let heads=self.part_rows(ui,"heads");
            if !ui.get_raw_mode() {
                if ui.get_cross() {
                    self.update_part_people(ui, &chars);
                }
                self.render_part_galleries(ui, &bodies, &heads);
            }
            ui.set_parts_ready(false);
            let valid=if ui.get_raw_mode(){
                let indices=[ui.get_body_index(),ui.get_face_index(),ui.get_hair_index()];
                let selected = std::array::from_fn::<_, 3, _>(|i| {
                    usize::try_from(indices[i]).ok().and_then(|index| self.raw[i].get(index))
                });
                let labels = selected.map(|choice| choice.map_or("尚未选择", |choice| choice.label.as_str()));
                let values = selected.map(|choice| choice.map_or_else(String::new, |choice| choice.asset.clone()));
                ui.set_detail(format!("身体 {}\n\n脸部 {}\n\n头发 {}",labels[0],labels[1],labels[2]).into());
                for kind in ["body","head"] {
                    let id=people_catalog::raw_part(&self.snapshot,kind,&values[0],&values[1],&values[2]);
                    let placeholder=if (kind=="body"&&values[0].is_empty())||(kind=="head"&&(values[1].is_empty()||values[2].is_empty())) {"请选择部件"} else if let Some(id)=id {
                        let req=json!({"version":1,"action":"load_part_thumbnail","kind":kind,"part_id":id});let k=self.image_key(&format!("part:{kind}:{id}"),&req);self.request(k.clone(),req);
                        if let Some(p)=self.cache.get(&k){if kind=="body"{pictures.body=p.body.clone();}else{pictures.head=p.head.clone();}}
                        if self.requested.contains(&k){"加载中…"}else{"暂无对应图片"}
                    }else{"暂无对应图片"};
                    if kind=="body"{ui.set_body_placeholder(placeholder.into());}else{ui.set_head_placeholder(placeholder.into());}
                }
                let valid=values.iter().all(|x|!x.is_empty());ui.set_parts_ready(valid);valid}else{
                let b=bodies.iter().find(|v|s(v,"id")==self.body);let h=heads.iter().find(|v|s(v,"id")==self.head);let bk=self.image_key(&format!("part:body:{}",self.body),&json!({"action":"load_part_thumbnail","kind":"body","part_id":self.body}));let hk=self.image_key(&format!("part:head:{}",self.head),&json!({"action":"load_part_thumbnail","kind":"head","part_id":self.head}));pictures.body=self.cache.get(&bk).map(|p|p.body.clone()).unwrap_or_default();pictures.head=self.cache.get(&hk).map(|p|p.head.clone()).unwrap_or_default();let mut details=format!("身体：{}\n头部：{}",b.map(|v|s(v,"name")).unwrap_or("尚未选择"),h.map(|v|s(v,"name")).unwrap_or("尚未选择"));
                let mut valid=false;
                if let (Some(body),Some(head))=(b,h){
                    let selected=model_parts::selection(body,head);
                    ui.set_parts_ready(selected.is_some());
                    valid=if body["provisional"]==true||head["provisional"]==true{
                        if let Some(names)=selected {
                            details.push_str(&format!("\n原始组合 · 脸部 {}\n{}",names[1],if body["downloaded"]==true&&head["downloaded"]==true{"模型已缓存"}else{"请按需下载所选模型"}));true
                        }else{details.push_str("\n缺少可确认的模型或脸部，请切换原始部件选择。");false}
                    }else{true};
                }
                ui.set_detail(details.into());valid};ui.set_save_ready(self.tx.is_some()&&flag(&self.snapshot,"writable")&&valid&&self.save.is_none());
        }
        if matches!(page, 0 | 1 | 2 | 5) {
            let query=ui.get_resource_search().to_lowercase();
            let resources=rows(&self.snapshot,"scene_resources");
            if !actors.iter().any(|v|key(v)==self.actor){self.actor=actors.first().map(key).unwrap_or_default();}
            ui.set_actor_count(actors.len().min(i32::MAX as usize) as i32);
            let actor_no=actors.iter().position(|v|key(v)==self.actor);
            ui.set_actor_number(actor_no.map(|i|format!("{:02}",i+1)).unwrap_or_default().into());
            ui.set_actors(model(actors.iter().enumerate().filter(|(i,_)| {
                let id=&actor_identities[*i];
                query.is_empty()
                    || id.display_name.to_lowercase().contains(&query)
                    || id.object_name.to_lowercase().contains(&query)
                    || id.char_id.to_lowercase().contains(&query)
            }).map(|(i,v)| {
                let id=&actor_identities[i];
                let visibility=actor_visibility(&resources,v);
                let portrait=self.portraits.as_ref().and_then(|images|images.get(id.char_id.as_str()));
                let origin=if flag(v,"owned"){"新增"}else{"原有"};
                let detail=if id.object_name.is_empty() {
                    if flag(v,"owned"){"本插件新增".to_owned()}else{"场景原有人物".to_owned()}
                } else {
                    format!("{origin} · {}", id.object_name)
                };
                Entry {
                    key:key(v).into(),
                    label:id.display_name.clone().into(),
                    avatar:format!("{:02}",i+1).into(),
                    head:portrait.cloned().unwrap_or_default(),head_ready:portrait.is_some(),
                    detail:detail.into(),
                    selected:key(v)==self.actor,
                    hidden:visibility.is_some_and(|resource|flag(resource,"hidden")),
                    hidden_known:visibility.is_some(),
                    ..Default::default()
                }
            }).collect()));
            if page == 2 {
                let scene_name=s(&self.snapshot,"active_scene_name");
                let filters=[ui.get_fixed_search(),ui.get_moving_search()];
                let filters=[filters[0].as_str(),filters[1].as_str()];
                let motion=&self.snapshot["motion_assets"];
                let workspace=if motion.is_object() {
                    ui.set_workspace_feedback(if self.message.is_empty() {"Motion 同源候选 · 时间轴道具只读".into()}else{self.message.clone().into()});
                    motion_assets::project(motion,&resources,scene_name,&self.resource,&self.collapsed,filters,&self.notes)
                }else{
                    ui.set_workspace_feedback(if self.message.is_empty()&&flag(&self.snapshot,"in_live")&&ui.get_motion_present(){
                        "当前显示 Actors 本地候选。打开 Loader 的 GakuActors 面板可同步 Motion。".into()
                    }else{self.message.clone().into()});
                    scene_workspace::project(&resources,scene_name,&self.resource,&self.collapsed,filters,&self.notes)
                };
                ui.set_fixed_count(format!("{} 个节点",workspace.fixed_count).into());
                ui.set_moving_count(format!("{} 组道具",workspace.moving_count).into());
                ui.set_fixed_assets(model(workspace.fixed));
                ui.set_moving_assets(model(workspace.moving));
                ui.set_asset_name(workspace.detail.name.into());
                ui.set_asset_tag(workspace.detail.tags.into());
                ui.set_asset_state(workspace.detail.state.into());
                ui.set_asset_path(workspace.detail.path.into());
                ui.set_note_writable(!self.notes_error&&self.notes_path.is_some()&&workspace.detail.note_writable);
                self.tree_rows=workspace.rows;
            }
            if matches!(page, 0 | 1 | 5) {
                ui.set_stage_markers(model(stage_markers(&actors,&actor_identities,&self.actor)));
                if let Some((idx,a))=actors.iter().enumerate().find(|(_,v)|key(v)==self.actor){
                    let id=&actor_identities[idx];
                    ui.set_actor_selection(id.display_name.clone().into());
                    ui.set_actor_object_name(id.object_name.clone().into());
                    ui.set_actor_owned(flag(a,"owned"));
                    ui.set_pose_supported(flag(a,"pose_supported"));
                    ui.set_actor_body(s(a,"bodyAsset").into());
                    ui.set_actor_face(s(a,"faceAsset").into());
                    ui.set_actor_hair(s(a,"hairAsset").into());
                    let visibility=actor_visibility(&resources,a);
                    ui.set_actor_hidden(visibility.is_some_and(|resource|flag(resource,"hidden")));
                    ui.set_can_hide(ready&&flag(&self.snapshot,"resource_enabled")&&visibility.is_some_and(|resource|!flag(resource,"locked")));
                    if self.pose_dirty {
                        let p=&a["position"];
                        let target=[ui.get_x_value().parse::<f32>().unwrap_or(0.0),ui.get_y_value().parse::<f32>().unwrap_or(0.0),ui.get_z_value().parse::<f32>().unwrap_or(0.0)];
                        if (0..3).all(|i|p[i].as_f64().is_some_and(|v|(v-target[i] as f64).abs()<0.02)){self.pose_dirty=false;}
                    }
                    if !self.pose_dirty{self.position(ui,a);}
                    if let Some((id,rev))=self.reset_yaw {
                        if self.snapshot["pose_reset_yaw_actor"].as_i64()==Some(id)&&self.snapshot["pose_reset_yaw_revision"].as_u64().unwrap_or(0)>rev {
                            if let Some(y)=self.snapshot["pose_reset_yaw"].as_f64(){let y=signed_yaw(y);ui.set_yaw_pos(y as f32);ui.set_yaw_value(format!("{y:.1}").into());self.yaw_dirty=true;}
                            self.reset_yaw=None;
                        }
                    }
                    if let Some(y)=a["yaw"].as_f64(){
                        if self.yaw_dirty&&signed_yaw(y-ui.get_yaw_pos() as f64).abs()<0.25{self.yaw_dirty=false;}
                        if !self.yaw_dirty{let y=signed_yaw(y);ui.set_yaw_pos(y as f32);ui.set_yaw_value(format!("{y:.1}").into());}
                    }
                    if let Some((id,rev))=self.reset{
                        if self.snapshot["pose_reset_actor"].as_i64()==Some(id)&&self.snapshot["pose_reset_revision"].as_u64().unwrap_or(0)>rev {self.position(ui,a);self.pose_dirty=false;self.reset=None;}
                    }
                }
            }
        }
        self.render_face(ui);
        ui.set_selected_body_ready(pictures.body.size().width>0);ui.set_selected_head_ready(pictures.head.size().width>0);ui.set_selected_body(pictures.body);ui.set_selected_head(pictures.head);
        // Replace queued work in one step so previous pages cannot delay this page.
        *self.picture_queue.lock().unwrap() = std::mem::take(&mut self.visible_pictures);
    }
    fn paged(&mut self,xs:&[Value],i:usize)->Vec<Value>{self.pages[i]=self.pages[i].min(xs.len().saturating_sub(1)/PAGE);xs.iter().skip(self.pages[i]*PAGE).take(PAGE).cloned().collect()}
    fn pager(&self,n:usize,i:usize)->String{format!("{} / {}",self.pages[i]+1,n.saturating_sub(1)/PAGE+1)}
    fn raw_choices(&mut self, ui: &Manager) {
        let indices = [ui.get_body_index(), ui.get_face_index(), ui.get_hair_index()];
        let choices = people_catalog::raw_choices(&self.snapshot, &self.character, ui.get_cross());
        for (i, values) in choices.into_iter().enumerate() {
            if values == self.raw[i] { continue; }
            let selected = usize::try_from(indices[i]).ok().and_then(|index| self.raw[i].get(index))
                .and_then(|previous| values.iter().position(|choice| choice.asset == previous.asset))
                .map_or(-1, |index| index as i32);
            let labels = strings(values.iter().map(|choice| choice.label.clone()).collect());
            self.raw[i] = values;
            match i {
                0 => { ui.set_raw_bodies(labels); ui.set_body_index(selected); }
                1 => { ui.set_raw_faces(labels); ui.set_face_index(selected); }
                _ => { ui.set_raw_hairs(labels); ui.set_hair_index(selected); }
            }
        }
    }
    fn head_sources(&self,ui:&Manager)->Option<[String;3]> {
        let (body,face)=if ui.get_raw_mode(){
            (self.raw[0].get(ui.get_body_index() as usize)?.asset.clone(),
             self.raw[1].get(ui.get_face_index() as usize)?.asset.clone())
        }else{
            let body=self.snapshot["bodies"].as_array()?.iter().find(|r|r["id"]==self.body)?;
            let head=self.snapshot["heads"].as_array()?.iter().find(|r|r["id"]==self.head)?;
            let face=s(head,"face_resource");
            if face.is_empty(){return None;}
            let asset=s(body,"resource");
            (if asset.is_empty(){format!("mdl_chr_{}_body",self.body)}else{asset.to_owned()},face.to_owned())
        };
        let id=if ui.get_raw_mode(){
            self.snapshot["bodies"].as_array()?.iter().find(|r|r["resource"]==body).map_or("",|r|s(r,"id"))
        }else{&self.body};
        let paired=format!("costume_head_{id}");
        let head_id=self.snapshot["presets"].as_array().into_iter().flatten()
            .find(|p|!id.is_empty() && p["builtin"]==true && p["body"]==id)
            .map_or(paired.as_str(),|p|s(p,"head"));
        let original=self.snapshot["heads"].as_array().into_iter().flatten()
            .find(|h|h["id"]==head_id).map_or("",|h|s(h,"face_resource"));
        Some([body,face,original.to_owned()])
    }
    fn reset_head(&mut self,ui:&Manager){
        self.measure_ticket+=1;
        ui.set_measuring(false);
        ui.set_head_size(1000);
    }
    fn act(&mut self,ui:&Manager,action:&str,arg:&str){
        if matches!(action,"new"|"edit") || (action=="body" && self.body!=arg) || (action=="head" && self.head!=arg){
            self.reset_head(ui);
        }
        self.message.clear();match action {
            "nav"=>{
                ui.set_tools_menu(false);
                let requested=arg.parse().unwrap_or(0);
                if requested==1 {
                    ui.set_page(0);
                    ui.set_scene_dock_open(true);
                    ui.set_inspector_tab(1);
                } else {
                    let page=match requested{0|2|4=>requested,3=>2,_=>0};
                    ui.set_page(page);
                    if page==0 { ui.set_map_large(false); ui.set_inspector_tab(0); }
                }
                self.pose_dirty=false;
            },
            "character"=>{self.character=arg.into();self.preset.clear();self.pages=[0;3];ui.set_preset_filter(0);ui.set_preset_search("".into());ui.set_inspector_tab(0);ui.set_map_large(false);},
            "preset"=>{self.preset=arg.into();ui.set_inspector_tab(0);},
            "preset-filter"=>{self.pages[0]=0;},
            "clear-preset-filter"=>{ui.set_preset_filter(0);ui.set_preset_search("".into());self.pages[0]=0;},
            "body-person" | "head-person" => {
                let (index, selected) = if action == "body-person" {
                    (0, ui.get_body_person_index())
                } else {
                    (1, ui.get_head_person_index())
                };
                if let Some((id, _)) = usize::try_from(selected).ok().and_then(|i| self.part_people.get(i)) {
                    self.part_filter[index].clone_from(id);
                    self.pages[index + 1] = 0;
                }
            },
            "preset-page"|"body-page"|"head-page"=>{let i=if action=="preset-page"{0}else if action=="body-page"{1}else{2};self.pages[i]=if arg=="-1"{self.pages[i].saturating_sub(1)}else{self.pages[i]+1};},
            "model-filter"=>{self.pages[1]=0;self.pages[2]=0;},
            "measure-head"=>{
                if ui.get_measuring(){return;}
                if let Some(selection)=self.head_sources(ui){
                    self.measure_ticket+=1;
                    if self.tx.as_ref().is_some_and(|tx|tx.try_send(Work::Measure(self.measure_ticket,selection)).is_ok()){
                        ui.set_measuring(true);
                    }else{self.message="测量队列忙，请重试".into();}
                }else{self.message="请先选择身体与脸部，并确认模型目录已读取".into();}
            },
            "prepare-parts"=>{
                let names=if ui.get_raw_mode(){
                    [ui.get_body_index(),ui.get_face_index(),ui.get_hair_index()].iter().enumerate()
                        .map(|(i,&idx)|self.raw[i].get(idx as usize).map(|r|r.asset.clone())).collect::<Option<Vec<_>>>()
                }else{self.gallery_parts().map(|parts|parts.to_vec())};
                if let (Some(names),Some(tx))=(names,&self.tx){
                    if tx.try_send(Work::PrepareParts(names)).is_ok(){ui.set_parts_busy(true);self.message="正在校验并下载所选模型及依赖…".into();}
                    else{self.message="操作队列忙，请重试".into();}
                }else{self.message="请先选择完整部件".into();}
            },
            "body"=>{
                let paired=format!("costume_head_{arg}");
                if self.head.is_empty()||self.head==format!("costume_head_{}",self.body){
                    if self.snapshot["heads"].as_array().into_iter().flatten().any(|h|h["id"]==paired&&h["missing_model"]!=true){
                        self.head=paired;
                    }
                }
                self.body=arg.into();
            },"head"=>self.head=arg.into(),"actor"=>{self.actor=arg.into();self.pose_dirty=false;self.yaw_dirty=false;ui.set_yaw_value("未读取".into());ui.set_yaw_pos(0.0);ui.set_inspector_tab(1);ui.set_scene_dock_open(true);},"use-as-reference"=>{if let Some(a)=self.actor_value(){self.reference=a["instance"].as_i64().unwrap_or(0);ui.set_inspector_tab(0);let id=resolve_actor_identity(&a,&rows(&self.snapshot,"characters"),&rows(&self.snapshot,"presets"));self.message=format!("已将“{}”设为入场参考位置",id.display_name);}},"resource"=>{self.resource=arg.into();let note=self.tree_rows.iter().find(|r|r.key==self.resource).map(|r|r.note.clone()).unwrap_or_default();ui.set_resource_note(note.into());},
            "tree-toggle"=>{let group=matches!(arg,"fixed-structure"|"fixed-background"|"fixed-lighting");let collapse=if group{Some(arg.to_owned())}else{self.tree_rows.iter().find(|r|r.key==arg).map(|r|r.collapse_key.clone())};if let Some(k)=collapse{if !self.collapsed.remove(&k){self.collapsed.insert(k);}}},
            "save-note"=>{if !self.notes_error {if let (Some(path),Some(note_key),Some(tx))=(self.notes_path.clone(),self.tree_rows.iter().find(|r|r.key==self.resource).and_then(|r|r.note_key.clone()),self.tx.as_ref()){let note=ui.get_resource_note().trim().to_owned();if !scene_tree::valid_note(&note){self.message="备注过长或包含控制字符。".into();}else{let mut updated=self.notes.clone();if note.is_empty(){updated.remove(&note_key);}else{updated.insert(note_key,note);}if tx.try_send(Work::SaveNotes(path,updated.clone())).is_ok(){self.notes=updated;self.message="正在保存备注…".into();}else{self.message="操作队列忙，请稍后重试。".into();}}}}},
            "new"|"edit"=>{self.pages=[0;3];self.part_filter=Default::default();self.edit_id.clear();self.body.clear();self.head.clear();ui.set_preset_name("".into());ui.set_raw_mode(false);ui.set_cross(false);ui.set_body_index(-1);ui.set_face_index(-1);ui.set_hair_index(-1);self.raw_choices(ui);
                if action=="edit" {if let Some(p)=rows(&self.snapshot,"presets").into_iter().find(|v|s(v,"id")==self.preset){if !flag(&p,"builtin"){self.edit_id=s(&p,"id").into();}ui.set_head_size(p["headPermille"].as_i64().unwrap_or(1000) as i32);ui.set_preset_name(s(&p,"name").into());self.body=s(&p,"body").into();self.head=s(&p,"head").into();
                let cross=["bodyAsset","faceAsset","hairAsset"].iter().any(|key|s(&p,key).strip_prefix("mdl_chr_").and_then(|a|a.split_once('-')).is_some_and(|(owner,_)|owner!=self.character))
                    || [("bodies",&self.body),("heads",&self.head)].iter().any(|(key,id)|self.snapshot[*key].as_array().into_iter().flatten().any(|r|r["id"]==id.as_str()&&s(r,"character")!=self.character));
                ui.set_cross(cross);
                if !s(&p,"bodyAsset").is_empty(){ui.set_raw_mode(true);self.raw_choices(ui);for (i,k) in ["bodyAsset","faceAsset","hairAsset"].iter().enumerate(){let selected=self.raw[i].iter().position(|choice|choice.asset==s(&p,k)).map(|v|v as i32).unwrap_or(-1);match i{0=>ui.set_body_index(selected),1=>ui.set_face_index(selected),_=>ui.set_hair_index(selected)}}}}}ui.set_page(4);},
            "reconnect"=>{if let Some(tx)=&self.tx{if tx.try_send(Work::Reconnect).is_ok(){self.message="正在重新连接游戏插件…".into();}else{self.message="操作队列忙，请稍后重试。".into();}}},
            "scan"=>{
                if self.connected {
                    self.send(json!({"action":"read_pre_live_catalog"}));
                }
                if !self.catalog_scan {
                    if self.tx.as_ref().is_some_and(|tx|tx.try_send(Work::ReadCatalog).is_ok()) {
                        self.catalog_scan=true;
                        self.scan_progress="开始重新读取本地清单…".into();
                        self.message="正在读取本地人物和服装目录…".into();
                    } else {
                        self.message="操作队列忙，请稍后重试。".into();
                    }
                }
            },"scan-scene"=>self.send(json!({"action":"scan_scene"})),"scan-resources"=>self.send(json!({"action":"scan_resources"})),
            "creation"=>self.send(json!({"action":"enable_creation","enabled":!flag(&self.snapshot,"creation_enabled")})),
            "resources"=>self.send(json!({"action":"enable_resources","enabled":!flag(&self.snapshot,"resource_enabled")})),
            "camera"=>self.send(json!({"action":"free_camera","enabled":!flag(&self.snapshot,"free_camera_active")})),
            "live-pause"=>self.send(json!({"action":"live_pause","enabled":!flag(&self.snapshot,"live_pause_owned")})),
            "reference"=>{self.reference=rows(&self.snapshot,"actors").get(ui.get_reference_index().max(0) as usize).and_then(|a|a["instance"].as_i64()).unwrap_or(0);},
            "zoom"=>{let i=if arg=="head"{ui.get_selected_head()}else{ui.get_selected_body()};if i.size().width>0{ui.set_zoom_image(i);ui.set_zoom_title(if arg=="head"{"头部模型系统预览".into()}else{"身体服装系统预览".into()});ui.set_zoom_open(true);}},
            "external"=>{ui.set_page(5);ui.set_ext_import_menu(false);ui.set_ext_carrier_open(false);self.pose_dirty=false;},
            "ext-source"=>{
                let src=arg.parse::<i32>().unwrap_or(0).clamp(0,2);
                ui.set_ext_source(src);
                ui.set_pmx_view(src==2);
                ui.set_ext_group(0);
                ui.set_ext_query("".into());
                ui.set_ext_feedback("".into());
                external::load(ui,"");
            },
            "ext-person"=>{
                ui.set_ext_person_key(arg.into());
                ui.set_ext_index(0);
                ui.set_ext_feedback("".into());
                external::load(ui,"");
            },
            "ext-card"=>{
                let idx=arg.parse::<usize>().unwrap_or(0);
                let items=ui.get_external_models();
                if idx<items.row_count(){
                    for i in 0..items.row_count(){
                        if let Some(mut row)=items.row_data(i){
                            let want=i==idx;
                            if row.selected!=want{row.selected=want;items.set_row_data(i,row);}
                        }
                    }
                    ui.set_ext_index(idx as i32);
                    ui.set_ext_face(false);
                    ui.set_ext_more(false);
                    if let Some(row)=items.row_data(idx){ui.set_pmx_view(row.is_pmx);}
                }
            },
            "ext-mode"|"ext-refresh"|"ext-filter"|"ext-page"=>{
                if action=="ext-mode" {
                    let src=if arg=="pmx"{2}else if arg=="fbx"{1}else{0};
                    ui.set_ext_source(src);ui.set_pmx_view(src==2);ui.set_ext_group(0);ui.set_ext_query("".into());
                }
                ui.set_ext_feedback("".into());
                ui.set_ext_start(if action=="ext-page"{(ui.get_ext_start()+arg.parse::<i32>().unwrap_or(0)).max(0)}else{0});
                external::load(ui,"");
            },
            "ext-preset"=>if let Some(p)=rows(&self.snapshot,"presets").get(ui.get_ext_preset() as usize) {
                self.character=s(p,"character").into();self.preset=s(p,"id").into();self.pages=[0;3];
                ui.set_ext_carrier_open(false);
            },
            "external-import"=>external::import(ui),
            "ext-import-fbx"=>{ui.set_ext_import_menu(false);external::import_kind(ui,false);},
            "ext-import-pmx"=>{ui.set_ext_import_menu(false);external::import_kind(ui,true);},
            "card-delete"|"card-confirm"|"card-cancel"|"card-undo"=>self.cards.action(ui,action),
            "wear-changed"=>wardrobe::update_wear(ui),
            "outfit-zoom"|"wear-zoom"=>{
                let img=if action=="wear-zoom"{ui.get_wear_picture()}else{ui.get_tryon_picture()};
                if img.size().width>0{
                    ui.set_zoom_image(img);
                    ui.set_zoom_title(if action=="wear-zoom"{"来源模型 · 配饰示例"}else if ui.get_tryon_frames().row_count()==16{"拼装预览"}else{"来源造型示例"}.into());
                    ui.set_zoom_open(true);
                }
            },
            "outfit-complete"|"outfit-original"|"outfit-sync"=>wardrobe::action(ui,action,arg),
            "outfit-open"=>{
                ui.set_ext_import_menu(false);
                ui.set_inline_head(false);
                ui.set_mix_data(json!({"characters":self.snapshot["characters"],"presets":self.snapshot["presets"],
                    "heads":self.snapshot["heads"],"bodies":self.snapshot["bodies"],
                    "native_char":self.character,"native_preset":self.preset}).to_string().into());
                wardrobe::action(ui,action,arg);
            },
            "cross-parts"=>outfit::change_scope(ui),
            "mix-base"=>{ui.set_mix_full(false);ui.set_inline_head(false);outfit::select_base(ui);},
            "mix-kind"=>outfit::switch_kind(ui,arg=="native"),
            "mix-tryon-native"=>{ui.set_inline_head(false);outfit::tryon_native(ui);},
            "mix-accessory"=>outfit::pick_accessory(ui,arg),
            "mix-delete"=>ui.set_mix_status(outfit::delete(ui).err().unwrap_or_else(||"预设已删除，当前穿搭已保留".into()).into()),
            "preview-mode"=>ui.set_preview_cpu(arg=="cpu"),
            "mix-original"=>{
                if ui.get_wear_mode(){ui.set_mix_donor(0);outfit::donor(ui);ui.set_mix_face(0);ui.set_mix_hair(0);ui.set_mix_body(0);ui.set_mix_size(1000)}
                else if !ui.get_mix_full(){wardrobe::action(ui,"outfit-original","")}
            },
            "mix-donor"=>outfit::donor(ui),
            "mix-head"=>outfit::select_head(ui),
            "mix-choice"|"mix-size"=>{},
            "mix-show-all"=>{ui.set_saved_actor(0);outfit::saved(ui);},
            "mix-filter"=>outfit::saved(ui),
            "mix-save"=>ui.set_mix_status(outfit::save(ui).err().unwrap_or_else(||"已保存搭配".into()).into()),
            "mix-restore"=>ui.set_mix_status(outfit::restore(ui).err().unwrap_or_else(||"已恢复搭配".into()).into()),
            "mix-window"=>if let Some(req)=outfit::request(ui){wardrobe::orbit(ui,req)},
            "mix-spawn"=>if let Some(a)=rows(&self.snapshot,"actors").get(ui.get_reference_index() as usize){
                let presets=rows(&self.snapshot,"presets");
                let carrier=if self.preset.is_empty(){presets.first().map(|p|s(p,"id")).unwrap_or("")}else{&self.preset};
                if !arg.is_empty() && (!ui.get_can_spawn() || arg!=json!([a["instance"],carrier]).to_string()){
                    ui.set_mix_status("场景或参考人物已变化，请重新载入".into());
                }else if let Some(cmd)=outfit::spawn(ui,&a["instance"],carrier){
                    ui.set_scene_dock_open(true);
                    self.send(cmd);
                    ui.set_outfit_open(false);

                }else if !carrier.is_empty() && ui.get_outfit_ready() && !ui.get_wear_mode() && !ui.get_mix_full() && arg.is_empty(){
                    wardrobe::compose_and_load(ui,&a["instance"],carrier);
                }else{ui.set_mix_status("请确认已选齐部件和原生参考预设。".into())}
            }else{ui.set_mix_status("请先选择场景参考人物".into())},
            "orbit-native"=>if let Some(p)=rows(&self.snapshot,"presets").get(ui.get_ext_preset() as usize){
                match legacy::music::game_root(){
                    Ok(game)=>wardrobe::orbit(ui,json!({"native":p,"game":game,"mask":wardrobe::wear_mask(ui),"card":ui.get_wear_source().as_str()})),
                    Err(_)=>ui.set_orbit_status("请先配置游戏目录".into())
                }
            },
            "orbit-start"|"tryon-start"|"tryon-clear"|"outfit-person"|"outfit-preset"|"outfit-pick"|"outfit-build"=>wardrobe::action(ui,action,arg),
            "toggle-wings"|"toggle-stand"=>external::toggle_attachment(ui,arg,action=="toggle-wings"),
            "wear"|"take-off"=>{
                if let Some(a)=rows(&self.snapshot,"actors").get(ui.get_reference_index() as usize){
                    let req=if action=="wear"&&ui.get_wear_mode(){outfit::request(ui).unwrap_or_default()}else{Value::Null};
                    self.send(json!({"action":if action!="wear"{"take_off"}else if outfit::mask(ui)>=16{"wear_outfit"}else{"wear"},
                        "external_id":req["card"].as_str().unwrap_or(arg),"accessory_cards":req["accessory_cards"],"face_card":s(&req,"face_card"),"hair_card":s(&req,"hair_card"),
                        "headPermille":if req.is_null(){1000}else{ui.get_mix_size()},"wear_mask":outfit::mask(ui),"instance":a["instance"],
                        "scene":a["scene"],"unique":a["unique"]}));
                    ui.set_outfit_open(false);
                }
            },
            "spawn-wearing"=>{
                let mask=wardrobe::wear_mask(ui);
                if mask!=0 && !self.preset.is_empty() && !arg.is_empty(){
                    if let Some(a)=rows(&self.snapshot,"actors").get(ui.get_reference_index() as usize){
                        self.send(json!({"action":"spawn_wearing","external_id":arg,"wear_mask":mask,"preset_id":self.preset,"instance":a["instance"]}));
                        ui.set_outfit_open(false);
                    }
                }
            },
            "external-spawn"=>{
                let presets=rows(&self.snapshot,"presets");
                let carrier=if self.preset.is_empty(){presets.first().map(|p|s(p,"id")).unwrap_or("")}else{&self.preset};
                if !carrier.is_empty() && ui.get_reference_index()>=0 {
                    if let Some(a)=rows(&self.snapshot,"actors").get(ui.get_reference_index() as usize){
                        ui.set_scene_dock_open(true);
                        self.send(json!({"action":"spawn_external","external_id":arg,"preset_id":carrier,"instance":a["instance"]}));
                    }
                }else{self.message="请先确认人物目录已读取并选择参考站位".into();}
            },
            "spawn"=>{if let Some(a)=rows(&self.snapshot,"actors").get(ui.get_reference_index().max(0) as usize){ui.set_scene_dock_open(true);self.send(json!({"action":"spawn","preset_id":self.preset,"instance":a["instance"]}));}},
            "slider-move"=>{self.pose_dirty=true;let mut values=[ui.get_x_value().parse::<f32>().unwrap_or(0.0),ui.get_y_value().parse::<f32>().unwrap_or(0.0),ui.get_z_value().parse::<f32>().unwrap_or(0.0)];match arg{"x"=>values[0]=ui.get_x_pos(),"y"=>values[1]=ui.get_y_pos(),"z"=>values[2]=ui.get_z_pos(),_=>{}}ui.set_x_value(format!("{:.2}",values[0]).into());ui.set_y_value(format!("{:.2}",values[1]).into());ui.set_z_value(format!("{:.2}",values[2]).into());if let Some(a)=self.actor_value(){self.send(json!({"action":"move","instance":a["instance"],"position":values}));}},
            "face"=>self.edit_face(ui,arg),
            "slider-yaw"=>{self.yaw_dirty=true;let value=ui.get_yaw_pos();ui.set_yaw_value(format!("{value:.1}").into());if let Some(a)=self.actor_value(){self.send(json!({"action":"set_yaw","instance":a["instance"],"degrees":f64::from(value).rem_euclid(360.0)}));}},
            "slider-yaw-end"=>{},
            "reset-yaw"=>{if let Some(a)=self.actor_value(){self.yaw_dirty=true;self.reset_yaw=Some((a["instance"].as_i64().unwrap_or(0),self.snapshot["pose_reset_yaw_revision"].as_u64().unwrap_or(0)));self.send(json!({"action":"reset_yaw","instance":a["instance"]}));}},
            "move"=>{self.pose_dirty=true;if let Some(a)=self.actor_value(){let values=[ui.get_x_value(),ui.get_y_value(),ui.get_z_value()];let p:Option<Vec<f64>>=values.iter().map(|x|x.parse::<f64>().ok().filter(|n|n.is_finite()&&n.abs()<=10000.0)).collect();if let Some(p)=p{self.send(json!({"action":"move","instance":a["instance"],"position":p}));}}},
            "reset"=>{if let Some(a)=self.actor_value(){self.reset=Some((a["instance"].as_i64().unwrap_or(0),self.snapshot["pose_reset_revision"].as_u64().unwrap_or(0)));self.send(json!({"action":"reset_position","instance":a["instance"]}));}},
            "turn"|"yaw"=>{if let Some(a)=self.actor_value(){let value=if action=="yaw"{ui.get_yaw_value().to_string()}else{arg.into()};if let Ok(n)=value.parse::<f64>() {if n.is_finite()&&n.abs()<=360.0 {self.send(json!({"action":if action=="yaw"{"set_yaw"}else{"turn"},"instance":a["instance"],"degrees":n}));}else{self.message="请输入有效角度（0–360）。".into();}}}},
            "hide-row-on"|"hide-row-off"=>{if let Some(r)=self.tree_rows.iter().find(|r|r.key==arg).map(|r|r.value.clone()){self.set_hidden(r,action=="hide-row-on");}return;},
            "hide"=>{if let Some(r)=self.resource_value(){self.hide(r);}},
            "hide-actor"=>{if let Some(a)=self.actor_value(){if let Some(r)=rows(&self.snapshot,"scene_resources").into_iter().find(|r|r["kind"]==0&&r["owner"]==a["instance"]&&!flag(r,"locked")){self.hide(r);}}},
            "choose-color"=>{let values=[ui.get_red_value(),ui.get_green_value(),ui.get_blue_value()];let current=values.map(|v|(v.parse::<f32>().unwrap_or(0.0).clamp(0.0,1.0)*255.0).round() as u8);if let Some(rgb)=color_dialog::choose(current){ui.set_red_value(format!("{:.4}",rgb[0] as f32/255.0).into());ui.set_green_value(format!("{:.4}",rgb[1] as f32/255.0).into());ui.set_blue_value(format!("{:.4}",rgb[2] as f32/255.0).into());ui.set_color_preview(slint::Color::from_rgb_u8(rgb[0],rgb[1],rgb[2]).into());}},
            "color-off"=>self.send(json!({"action":"camera_color","enabled":false,"color":[0,1,0,1]})),
            "color"=>{let rgb:Option<Vec<f64>>=[ui.get_red_value(),ui.get_green_value(),ui.get_blue_value()].iter().map(|x|x.parse::<f64>().ok().filter(|v|v.is_finite()&&(0.0..=1.0).contains(v))).collect();if let Some(mut rgb)=rgb{rgb.push(1.0);self.send(json!({"action":"camera_color","enabled":action=="color","color":rgb}));}else{self.message="RGB 请输入 0 到 1 的数值。".into();}},
            "delete"=>{if let Some(p)=rows(&self.snapshot,"presets").into_iter().find(|v|s(v,"id")==self.preset&&!flag(v,"builtin")){self.undo=Some(p.clone());self.confirm=Some(json!({"action":"delete_preset","preset_id":self.preset}));ui.set_confirmation(format!("删除预设“{}”？场景中已加入的人物不会被移除。",s(&p,"name")).into());}},
            "remove"=>{if let Some(a)=self.actor_value().filter(|a|flag(a,"owned")){let id=resolve_actor_identity(&a,&rows(&self.snapshot,"characters"),&rows(&self.snapshot,"presets"));self.confirm=Some(json!({"action":"remove","instance":a["instance"]}));ui.set_confirmation(format!("从场景移除“{}”？",id.display_name).into());}},
            "cancel"=>{self.confirm=None;ui.set_confirmation("".into());},"confirm"=>{if let Some(v)=self.confirm.take(){self.send(v);}ui.set_confirmation("".into());},
            "retry"=>{self.cache.clear();self.lru.clear();self.picture_retry.clear();},
            "save"=>self.save_preset(ui),
            "undo"=>{if let Some(mut p)=self.undo.clone(){p["builtin"]=false.into();self.submit_preset(p);}},
            "music"=>{if let Ok(exe)=std::env::current_exe(){use std::os::windows::process::CommandExt;if std::process::Command::new(exe).arg("--music-only").creation_flags(0x08000000).spawn().is_err(){self.message="乐库窗口无法启动。".into();}}},
            "check-update"=>{
                if !self.version_checking {
                    if let Some(vtx)=self.version_tx.clone() {
                        self.version_checking=true;
                        ui.set_version_checking(true);
                        ui.set_version_error(false);
                        ui.set_version_status("正在检查 GitHub 版本…".into());
                        std::thread::spawn(move || {
                            let cfg=version_check::RepoConfig::gaku_actors();
                            let outcome=version_check::check_github_release(&cfg,true);
                            let _=vtx.send((true,outcome));
                        });
                    }
                }
            },
            "open-repository"=>{
                let url=version_check::RepoConfig::gaku_actors().repository_url();
                if let Err(error)=version_check::open_github_url(&url){self.message=error;}
            },
            "open-release"=>{
                let url=if self.release_url.is_empty(){version_check::RepoConfig::gaku_actors().releases_page_url()}else{self.release_url.clone()};
                if let Err(e)=version_check::open_github_url(&url){self.message=e;}
            },_=>{}
        }self.render(ui);
    }
    fn hide(&mut self,r:Value){let hidden=!flag(&r,"hidden");self.set_hidden(r,hidden);}
    fn set_hidden(&mut self,r:Value,hidden:bool){if let Some(request)=visibility_request(&r,hidden){self.send(request);}}
    fn submit_preset(&mut self, preset: Value) {
        if self.save.is_some() { return; }
        let Some(tx) = &self.tx else {
            self.message = "预设保存服务不可用。".into();
            return;
        };
        let request = json!({"version":1,"action":"save_preset","preset":preset});
        if tx.try_send(Work::Command(request)).is_err() {
            self.message = "操作队列忙，请稍后重试。".into();
            return;
        }
        self.save = Some((preset, Instant::now()));
        self.message = "正在保存预设…".into();
    }

    fn gallery_parts(&self)->Option<[String;3]>{
        let body=self.snapshot["bodies"].as_array()?.iter().find(|r|r["id"]==self.body)?;
        let head=self.snapshot["heads"].as_array()?.iter().find(|r|r["id"]==self.head)?;
        model_parts::selection(body,head)
    }
    fn save_preset(&mut self,ui:&Manager){if self.save.is_some()||!ui.get_save_ready(){return;}let id=if self.edit_id.is_empty(){format!("user-{}",std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_nanos())}else{self.edit_id.clone()};let mut name=ui.get_preset_name().trim().to_owned();if name.is_empty(){let label=rows(&self.snapshot,"characters").into_iter().find(|v|s(v,"id")==self.character).map(|v|s(&v,"name").to_owned()).unwrap_or_else(||self.character.clone());name=format!("{} · 自定义组合",label);}if name.chars().any(char::is_control)||name.len()>160{self.message="预设名称过长或含控制字符。".into();return;}
        let mut p=json!({"id":id,"name":name,"character":self.character,"body":"","head":"","factory":"","bodyAsset":"","faceAsset":"","hairAsset":""});
        if ui.get_raw_mode(){for (i,k) in ["bodyAsset","faceAsset","hairAsset"].iter().enumerate(){let index=[ui.get_body_index(),ui.get_face_index(),ui.get_hair_index()][i];let Some(value)=usize::try_from(index).ok().and_then(|x|self.raw[i].get(x))else{return;};p[*k]=value.asset.clone().into();}}
        else if [("bodies",&self.body),("heads",&self.head)].iter().any(|(key,id)|self.snapshot[*key].as_array().into_iter().flatten().any(|r|s(r,"id")==id.as_str()&&r["provisional"]==true)){
            let Some(parts)=self.gallery_parts() else{self.message="原始模型不完整".into();return;};
            for (k,v) in ["bodyAsset","faceAsset","hairAsset"].into_iter().zip(parts){p[k]=v.into();}
        }else{p["body"]=self.body.clone().into();p["head"]=self.head.clone().into();}
        p["headPermille"]=ui.get_head_size().into();
        self.submit_preset(p);
    }
}

fn run()->Result<(),Box<dyn std::error::Error>>{
    // Only the software renderer is compiled and explicitly selected. Failure
    // is reported instead of silently falling back to a GPU backend.
    slint::BackendSelector::new().backend_name("winit".into()).renderer_name("software".into()).select()?;
    music_window::platform::configure_font_fallback();
    let ui=Manager::new()?;
    external::load(&ui,"");
    ui.set_desktop_version(env!("CARGO_PKG_VERSION").into());
    // Check the offline resource library in a separate process; network failure
    // and exporter work must never block the desktop or the game pipe.
    std::thread::spawn(|| {
        use std::os::windows::process::CommandExt;
        if let Some(script)=std::env::current_exe().ok().and_then(|p|p.parent().map(|p|p.join("Open-ResourceLibrary.ps1"))).filter(|p|p.is_file()) {
            let _=std::process::Command::new("powershell.exe").args(["-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass","-File"]).arg(script).arg("-NoBrowser").creation_flags(0x08000000).output();
        }
    });
    let (tx,rx)=mpsc::sync_channel(64);let (events_tx,events_rx)=mpsc::sync_channel(8);
    let (ver_tx,ver_rx)=mpsc::channel::<(bool,version_check::VersionOutcome)>();
    {
        let startup_vtx=ver_tx.clone();
        std::thread::spawn(move || {
            let cfg=version_check::RepoConfig::gaku_actors();
            let outcome=version_check::check_github_release(&cfg,false);
            let _=startup_vtx.send((false,outcome));
        });
    }
    let client=legacy::pipe::Client::from_args().ok();
    let picture_queue=PictureQueue::default();
    let worker_pictures=picture_queue.clone();
    std::thread::spawn(move||worker(client,rx,events_tx,worker_pictures));
    let notes_path=legacy::music::game_root().ok().map(|p|p.join("GakuLoader/Configs/gakuactors/scene-notes.json"));
    let (notes,notes_error)=match notes_path.as_ref().map(|p|scene_tree::load_notes(p)){Some(Ok(v))=>(v,false),Some(Err(_))=>(BTreeMap::new(),true),None=>(BTreeMap::new(),true)};
    let state=Rc::new(RefCell::new(State{face_preview:Default::default(),measure_ticket:0,scan_progress:String::new(),latest_notice:None,snapshot:json!({"status":"等待游戏和 GakuActors 插件"}),tx:Some(tx),connected:false,connection_detail:"正在检测游戏".into(),character:String::new(),preset:String::new(),actor:String::new(),resource:String::new(),body:String::new(),head:String::new(),edit_id:String::new(),raw:Default::default(),cache:HashMap::new(),lru:VecDeque::new(),requested:HashSet::new(),portraits:None,list_icons:legacy::music::game_root().ok().as_deref().map(legacy::icons::Cache::load).unwrap_or_default(),picture_queue,visible_pictures:VecDeque::new(),picture_retry:HashMap::new(),tree_rows:Vec::new(),collapsed:HashSet::new(),notes,notes_path:notes_path.clone(),notes_error,yaw_dirty:false,part_people:Vec::new(),part_filter:Default::default(),pages:[0;3],catalog_scan:false,game_configured:notes_path.is_some(),reference:0,cards:Default::default(),confirm:None,undo:None,save:None,message:String::new(),pose_dirty:false,reset:None,reset_yaw:None,version_tx:Some(ver_tx),version_checking:true,release_url:version_check::RepoConfig::gaku_actors().releases_page_url()}));
    let library=Rc::new(RefCell::new(resource_library::Library::new()));
    let weak=ui.as_weak();let lib=library.clone();ui.on_library_action(move|action,arg|{if let Some(ui)=weak.upgrade(){lib.borrow_mut().action(&ui,&action,&arg);}});
    ui.on_inline_move(inline_preview::camera);
    let weak=ui.as_weak();let st=state.clone();ui.on_action(move|a,b|{
        if let Some(ui)=weak.upgrade(){
            let mut state=st.borrow_mut();
            if matches!(a.as_str(),"mix-original"|"mix-kind"|"mix-tryon-native"|"mix-accessory"|"cross-parts"|"mix-base"|"mix-head"|"mix-choice"|"mix-donor"|"outfit-pick"|"outfit-preset"|"wear-changed"|"mix-window"){
                ui.set_mix_status("".into());ui.set_orbit_status("".into());ui.set_mix_saved_index(0);
            }
            if a.as_str()!="inline-refresh"{state.act(&ui,&a,&b);}
            if ui.get_outfit_open() && matches!(a.as_str(),"mix-original"|"mix-kind"|"mix-tryon-native"|"mix-base"|"mix-head"|"mix-donor"|"mix-choice"|"cross-parts"|"outfit-pick"|"outfit-preset"){
                outfit::saved(&ui);
            }
            if matches!(a.as_str(),"mix-size"|"preview-mode"|"mix-kind"|"mix-tryon-native"|"mix-accessory"|"mix-original"|"cross-parts"|"mix-base"|"mix-donor"|"mix-head"|"mix-choice"|"mix-restore"|"mix-spawn"|"wear"|"take-off"|"inline-refresh"|"outfit-pick"|"outfit-person"|"outfit-preset"|"wear-changed"|"ext-preset"|"tryon-clear"|"tryon-start"|"outfit-build"){
                inline_preview::refresh(&ui,&state.snapshot);
            }
        }
    });
    let weak = ui.as_weak();
    let check_state = state.clone();
    ui.on_check_pictures(move || {
        let Some(ui) = weak.upgrade() else { return; };
        let snapshot = check_state.borrow().snapshot.clone();
        ui.set_picture_check_result("正在检查人物预览图…".into());
        ui.set_picture_checking(true);
        let weak = weak.clone();
        let worker = std::thread::Builder::new().spawn(move || {
            let result = legacy::music::game_root()
                .map(|game| picture_check::check(&game, &snapshot))
                .unwrap_or_else(|error| format!("无法检查人物预览图：{error}"));
            let _ = weak.upgrade_in_event_loop(move |ui| {
                ui.set_picture_check_result(result.into());
                ui.set_picture_checking(false);
            });
        });
        if let Err(error) = worker {
            ui.set_picture_check_result(format!("无法启动图片检查：{error}").into());
            ui.set_picture_checking(false);
        }
    });

    let weak=ui.as_weak();let st=state.clone();ui.on_changed(move|kind|{if let Some(ui)=weak.upgrade(){let mut st=st.borrow_mut();if kind=="preset-search"{st.pages[0]=0;}if matches!(kind.as_str(),"raw"|"raw-selection"|"cross"){st.reset_head(&ui);}if kind=="cross"{st.body.clear();st.head.clear();st.pages=[0;3];st.raw_choices(&ui);}st.render(&ui);}});
    state.borrow_mut().render(&ui);
    ui.show()?;
    let mut startup_size_ready=apply_initial_window_size(ui.window());
    {let weak=ui.as_weak();let state=state.clone();ui.on_drag_position(move |axis,delta|{let Some(ui)=weak.upgrade()else{return;};if !delta.is_finite()||delta==0.0{return;}let mut st=state.borrow_mut();if axis.as_str()=="朝向" {let value=signed_yaw(ui.get_yaw_pos() as f64+delta as f64*0.1);ui.set_yaw_pos(value as f32);ui.set_yaw_value(format!("{value:.1}").into());st.yaw_dirty=true;if let Some(a)=st.actor_value(){st.send(json!({"action":"set_yaw","instance":a["instance"],"degrees":value.rem_euclid(360.0)}));}return;}let mut values=[ui.get_x_value().parse::<f64>().unwrap_or(0.0),ui.get_y_value().parse::<f64>().unwrap_or(0.0),ui.get_z_value().parse::<f64>().unwrap_or(0.0)];let i=match axis.as_str(){"X"=>0,"Y"=>1,"Z"=>2,_=>return};let current=match i{0=>ui.get_x_pos(),1=>ui.get_y_pos(),_=>ui.get_z_pos()};values[i]=(current as f64+delta as f64*0.01).clamp(-10000.0,10000.0);match i{0=>{ui.set_x_pos(values[i] as f32);ui.set_x_value(format!("{:.2}",values[i]).into());},1=>{ui.set_y_pos(values[i] as f32);ui.set_y_value(format!("{:.2}",values[i]).into());},_=>{ui.set_z_pos(values[i] as f32);ui.set_z_value(format!("{:.2}",values[i]).into());}};st.pose_dirty=true;if let Some(a)=st.actor_value(){st.send(json!({"action":"move","instance":a["instance"],"position":values}));}});}
    let timer=slint::Timer::default();let weak=ui.as_weak();let lib=library.clone();let mut title_bar_ready=false;timer.start(slint::TimerMode::Repeated,Duration::from_millis(160),move||{let Some(ui)=weak.upgrade()else{return;};lib.borrow_mut().poll(&ui);if !startup_size_ready{startup_size_ready=apply_initial_window_size(ui.window());}if !title_bar_ready{title_bar_ready=music_window::platform::sync_title_bar(ui.window(),2);}let mut st=state.borrow_mut();for (manual,outcome) in ver_rx.try_iter(){st.version_checking=false;ui.set_version_checking(false);ui.set_version_error(manual && matches!(&outcome,version_check::VersionOutcome::Failed{..}));match outcome{version_check::VersionOutcome::UpdateAvailable{latest_tag,html_url,prerelease,..}=>{st.release_url=html_url;ui.set_version_has_update(true);ui.set_version_latest_tag(latest_tag.clone().into());ui.set_version_status(if prerelease{format!("发现预发布版 {latest_tag}")}else{format!("发现新版本 {latest_tag}")}.into());},version_check::VersionOutcome::UpToDate{html_url,..}=>{st.release_url=html_url;ui.set_version_has_update(false);ui.set_version_latest_tag("".into());ui.set_version_status("已是最新版本".into());},version_check::VersionOutcome::AheadOfRelease{latest_tag,html_url,..}=>{st.release_url=html_url;ui.set_version_has_update(false);ui.set_version_latest_tag("".into());ui.set_version_status(format!("本地开发版（线上 {latest_tag}）").into());},version_check::VersionOutcome::Failed{reason}=>{ui.set_version_has_update(false);ui.set_version_latest_tag("".into());ui.set_version_status(if manual{reason}else{String::new()}.into());}}}let now=Instant::now();let retry_count=st.picture_retry.len();st.picture_retry.retain(|_, deadline| *deadline>now);let mut dirty=retry_count!=st.picture_retry.len();for e in events_rx.try_iter().take(16){dirty=true;match e {Event::IconsUpdated(cache)=>{if st.catalog_scan{st.cache.clear();st.lru.clear();}st.list_icons=cache;st.portraits=None;st.picture_retry.clear();let empty:Vec<_>=st.cache.iter().filter(|(k,p)|if k.starts_with("part:body:"){p.body.size().width==0}else if k.starts_with("part:head:"){p.head.size().width==0}else{p.body.size().width==0||p.head.size().width==0}).map(|(k,_)|k.clone()).collect();for k in empty{st.cache.remove(&k);st.lru.retain(|x|x!=&k);}},Event::Snapshot(v)=>{if flag(&v,"runtime")&&st.message=="游戏连接已断开，正在等待重新连接。"{st.message.clear();}st.accept_snapshot(v);},Event::Measured(ticket,selection,result)=>{
            if ticket==st.measure_ticket {
                ui.set_measuring(false);
                if ui.get_page()==4 && st.head_sources(&ui).as_ref()==Some(&selection){
                    match result {
                        Ok(n)=>{ui.set_head_size(n);st.message=format!("已匹配原头大小 {:.1}% · 保存后重新加入场景生效",n as f32/10.0);}
                        Err(e)=>st.message=format!("头部测量失败，已保留原比例 · {e}"),
                    }
                }
            }
        },Event::PartsFinished(msg)=>{ui.set_parts_busy(false);st.message=msg;},Event::Picture(k,a,b)=>st.picture(k,a,b),Event::NotesSaved(result)=>{st.message=match result{Ok(())=>"备注已保存。".into(),Err(e)=>format!("备注保存失败：{e}")};},Event::CatalogProgress(msg)=>{st.scan_progress=msg;},Event::CatalogRead(result)=>{st.scan_progress.clear();st.catalog_scan=false;st.message=result.unwrap_or_else(|e|format!("读取本地人物目录失败：{e}"));},Event::PresetWriteFailed(error)=>{st.save=None;st.message=error;},Event::Probe(notice)=>{if st.message=="游戏连接已断开，正在等待重新连接。"||st.message.ends_with("；窗口会继续自动检测。") {st.message=format!("{notice}；窗口会继续自动检测。");}st.connection_detail=notice;},Event::RetryFailed(notice)=>{st.connection_detail=notice.clone();st.message=format!("{notice}；窗口会继续自动检测。");},Event::Connected=>{st.connected=true;st.connection_detail.clear();st.message.clear();},Event::Disconnected=>{st.connected=false;st.connection_detail="正在检测游戏".into();st.requested.clear();st.snapshot=json!({"status":"游戏连接已断开，等待重新连接","runtime":false});st.message="游戏连接已断开，正在等待重新连接。".into();}}}if dirty||st.save.is_some()||st.catalog_scan{st.render(&ui);}});
    music_window::platform::sync_title_bar(ui.window(),2);
    ui.run()?;Ok(())
}
fn main(){
    if std::env::args().any(|arg|arg=="--prepare-list-icons"){
        let result=legacy::music::game_root().and_then(|game|{
            let (catalog, icons, status)=if std::env::args().any(|x|x=="--verify-catalog"){
                let progress=|msg:String|println!("{msg}");
                let values=offline_catalog::refresh_mode(&game,true,&progress)?;
                let data=model_parts::scan(&game,&[],Some(&progress))?;
                println!("models={}/{} damaged={}",data["ready"],data["parts"].as_object().map_or(0,|x|x.len()),data["damaged"]);
                values
            }else{offline_catalog::refresh(&game)?};
            println!("{status}");
            let (ready,total)=icons.prepare_list_pixels()?;
            let count=|kind:&str|catalog[kind].as_array().map_or(0,Vec::len);
            let mut checked=0;
            let mut with_icon=0;
            let mut max_page=Duration::ZERO;
            for kind in ["bodies","heads"]{
                if let Some(rows)=catalog[kind].as_array(){
                    for page in rows.chunks(PAGE){
                        let start=Instant::now();
                        for row in page{
                            let name=s(row,"thumbnail");
                            if !name.is_empty(){with_icon+=1;}
                            if icons.list_pixels(name).is_some(){checked+=1;}
                        }
                        max_page=max_page.max(start.elapsed());
                    }
                }
            }
            println!("list-icons={ready}/{total} characters={} bodies={} heads={} catalog-icons={checked}/{with_icon} max-page-ms={:.2}",count("characters"),count("bodies"),count("heads"),max_page.as_secs_f64()*1000.0);
            if ready==0 || ready!=total || count("bodies")==0 || count("heads")==0{
                return Err("离线人物目录或缩略图缓存不完整".into());
            }
            Ok(())
        });
        if let Err(error)=result{eprintln!("{error}");std::process::exit(1);}
        return;
    }
    if std::env::args().any(|a|a=="--music-only"){
        let Some(_owner)=single_instance::acquire(true) else{return};
        if let Err(e)=music_window::run(){eprintln!("{e}");}
        return;
    }
    let legacy_mode=std::env::args().skip(1).any(|a|a.starts_with("--model-icon")||a.starts_with("--music-")||a=="--self-test"||a=="--ipc-self-test");
    if legacy_mode{legacy::main();return;}
    let Some(_owner)=single_instance::acquire(false) else{return};
    if let Err(e)=run(){
        let message:Vec<u16>=format!("场景资源管理窗口无法启动。\n请确认安装文件完整，随后重新打开窗口。\n\n{e}").encode_utf16().chain(Some(0)).collect();
        let title:Vec<u16>="GakuActors".encode_utf16().chain(Some(0)).collect();
        #[link(name="user32")] extern "system" {fn MessageBoxW(owner:*mut std::ffi::c_void,text:*const u16,title:*const u16,flags:u32)->i32;}
        unsafe{MessageBoxW(std::ptr::null_mut(),message.as_ptr(),title.as_ptr(),0x10);}
        std::process::exit(1);
    }
}


#[cfg(test)] mod image_cache_tests { use super::*; #[test] fn key_tracks_icon_and_preset_but_not_catalog_revision(){let mut s=json!({"bodies":[{"id":"x","thumbnail":"icon"}],"catalog_revision":1});let r=json!({"action":"load_part_thumbnail","kind":"body","part_id":"x"});let k=image_key(&s,"part:body:x",&r);s["catalog_revision"]=2.into();assert_eq!(k,image_key(&s,"part:body:x",&r));s["bodies"][0]["thumbnail"]="new".into();assert_ne!(k,image_key(&s,"part:body:x",&r));} }
