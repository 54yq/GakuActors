//! Visual review for the same Slint window and snapshot projection as the shipped desktop.
use super::{key, model, rows, Entry, Manager, State};
use serde_json::{json, Value};
use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType};
use slint::platform::{Platform, PlatformError, WindowAdapter, WindowEvent};
use slint::{ComponentHandle, Model, PhysicalSize, Rgb8Pixel};
use std::{fs, path::Path, path::PathBuf, rc::Rc, sync::mpsc};

struct ReviewPlatform(Rc<MinimalSoftwareWindow>);
impl Platform for ReviewPlatform {
    fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, PlatformError> {
        Ok(self.0.clone())
    }
}

const SIZES: [(&str, u32, u32, f32); 3] = [
    ("desktop", 1440, 940, 1.0),
    ("dpi150", 1980, 1485, 1.5),
    ("compact", 880, 440, 1.0),
];

fn verify_home_geometry(ui: &Manager, size: &str) {
    let (nav, directory) = if size == "compact" { (142.0, 208.0) } else { (178.0, 268.0) };
    assert!((ui.get_review_nav_width() - nav).abs() < 2.0, "{size}: navigation expanded");
    assert!((ui.get_review_home_directory_width() - directory).abs() < 2.0, "{size}: directory width changed");
    let header_y = ui.get_review_header_action_y();
    assert!((13.0..=18.0).contains(&header_y), "{size}: header buttons are off center (y = {header_y})");
}

// Check the painted preset surface extends to the bottom of the directory.
fn verify_empty_panel(pixels: &[Rgb8Pixel], width: u32, height: u32, scale: f32, size: &str) {
    let panel_bottom = |x: u32| {
        ((height / 2)..height).rev().find(|&y| {
            let p = pixels[(y * width + x) as usize];
            (p.r, p.g, p.b) == (35, 38, 43)
        }).unwrap_or_else(|| panic!("{size}: no lower panel surface at {x}"))
    };
    let directory_x = if size == "compact" { 164.0 } else { 210.0 };
    let directory = panel_bottom((directory_x * scale) as u32);
    let presets = panel_bottom(width * 2 / 3);
    assert!(directory.abs_diff(presets) <= 3, "{size}: directory and preset bottoms differ ({directory}, {presets})");
}

fn capture(window: &MinimalSoftwareWindow, output: Option<&Path>, state: &str, sizes: &[(&str, u32, u32, f32)], manager: Option<&Manager>) {
    for &(size_name, width, height, scale) in sizes {
        window.dispatch_event(WindowEvent::ScaleFactorChanged { scale_factor: scale });
        window.set_size(PhysicalSize::new(width, height));
        assert!((window.scale_factor() - scale).abs() < 0.001);
        window.request_redraw();
        slint::platform::update_timers_and_animations();
        let mut pixels = vec![Rgb8Pixel::default(); (width * height) as usize];
        assert!(window.draw_if_needed(|renderer| { renderer.render(&mut pixels, width as usize); }));
        let top = pixels[(12 * width + width / 2) as usize];
        let body = pixels[(height * width - width - 12) as usize];
        assert_ne!((top.r, top.g, top.b), (0, 0, 0), "{state}/{size_name}: blank frame");
        assert!(top.r < 65 && body.r < 65, "{state}/{size_name}: unexpected light background");
        let name = format!("{state}-{size_name}");
        if state.starts_with("version-") {
            // Sample inside the left margin: the popup must hug its controls, never fill the sidebar.
            let menu_rows=(0..height).filter(|y|{
                let p=pixels[(*y*width+(16.0*scale) as u32)as usize];
                (p.r,p.g,p.b)==(32,37,52)
            }).count() as f32 / scale;
            let target=match state {"version-available"=>120., "version-error"=>130., _=>85.};
            assert!((menu_rows-target).abs()<10.,"{name} version menu height {menu_rows}");
        }
        if let Some(dir) = output {
            let file = fs::File::create(dir.join(format!("{name}.png"))).unwrap();
            let mut encoder = png::Encoder::new(file, width, height);
            encoder.set_color(png::ColorType::Rgb);
            let bytes: Vec<_> = pixels.iter().flat_map(|p| [p.r, p.g, p.b]).collect();
            encoder.write_header().unwrap().write_image_data(&bytes).unwrap();
        }
        if let Some(ui) = manager {
            if ui.get_libraries_unlocked() {
                use slint::{LogicalPosition, platform::PointerEventButton};
                // Check the actual navigation hit target, including its bottom edge.
                let y=if size_name=="compact" {222.0} else {322.0};
                let row=if size_name=="compact" {32.} else {40.};
                assert!(y>65. && y+row<=height as f32/scale,"{name}: music entry outside window at {y}");
                let called=Rc::new(std::cell::Cell::new(false));
                let result=called.clone();
                ui.on_action(move |action,_| result.set(action=="music"));
                for point in [y+2.,y+row/2.,y+row-2.] {
                called.set(false);
                let position=LogicalPosition::new(66.,point);
                window.dispatch_event(WindowEvent::PointerPressed{position,button:PointerEventButton::Left});
                window.dispatch_event(WindowEvent::PointerReleased{position,button:PointerEventButton::Left});
                assert!(called.get(),"{name}: click at {point} must trigger music");
                }
            }
            if state.starts_with("home-") {
                verify_home_geometry(ui, size_name);
                if matches!(state,"home-offline" | "home-startup-empty" | "zero-counts") {
                    verify_empty_panel(&pixels, width, height, scale, size_name);
                }
            }
        }
        println!("{name}: physical {width}x{height}, DPR {scale}");
    }
}

#[test]
fn render_native_review_matrix() {
    let output = std::env::var_os("GAKUACTORS_VISUAL_OUTPUT").map(PathBuf::from);
    if let Some(dir) = &output { fs::create_dir_all(dir).unwrap(); }
    let output = output.as_deref();
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(ReviewPlatform(window.clone()))).unwrap();
    crate::music_window::platform::configure_font_fallback();
    let ui = Manager::new().unwrap();
    ui.set_desktop_version(env!("CARGO_PKG_VERSION").into());
    assert_eq!(ui.get_page(), 0, "capture the actual startup page first");
    let fixture: Value = serde_json::from_str(include_str!("../../tests/visual-fixtures/night-workspace.json")).unwrap();
    let (tx, _rx) = mpsc::sync_channel(256);
    let mut state = State {
        snapshot: json!({"characters":fixture["characters"], "bodies":fixture["bodies"], "heads":fixture["heads"], "writable":true}),
        tx: Some(tx),
        connection_detail: "未检测到游戏启动".into(),
        game_configured: true,
        notes_path: Some(PathBuf::from("unused-visual-fixture.json")),
        ..Default::default()
    };
    state.render(&ui);
    ui.show().unwrap();
    assert_eq!(ui.get_presets().row_count(), 0);
    capture(&window, output, "home-offline", &SIZES, Some(&ui));
    state.snapshot = json!({"writable":true});
    state.render(&ui);
    assert_eq!(ui.get_characters().row_count(), 0);
    capture(&window, output, "home-startup-empty", &SIZES[..1], Some(&ui));
    state.act(&ui, "nav", "2");
    capture(&window, output, "scene-props-empty", &SIZES[..1], Some(&ui));
    state.act(&ui, "nav", "0");
    use slint::{LogicalPosition, platform::PointerEventButton};
    let position = LogicalPosition::new(92.0, 32.0);
    for count in 1..=10 {
        window.dispatch_event(WindowEvent::PointerPressed { position, button: PointerEventButton::Left });
        window.dispatch_event(WindowEvent::PointerReleased { position, button: PointerEventButton::Left });
        assert_eq!(ui.get_libraries_unlocked(), count == 10);
        if (5..10).contains(&count) {
            assert!(ui.get_unlock_hint().contains(&format!(" {} 次", 10 - count)));
        } else {
            assert!(ui.get_unlock_hint().is_empty());
        }
    }
    state.snapshot = fixture.clone();
    for (name, value) in [
        ("runtime", true), ("admitted", true), ("in_live", true), ("writable", true),
        ("resource_enabled", true), ("motion_handoff_available", true),
    ] {
        state.snapshot[name] = value.into();
    }
    state.snapshot["active_scene_name"] = "liv_workspace_demo".into();
    state.snapshot["resource_status"] = "已扫描当前场景".into();
    state.connected = true;
    state.render(&ui);
    assert_eq!(ui.get_presets().row_count(), 3);
    capture(&window, output, "home-populated", &SIZES, Some(&ui));
    if let Some(game)=std::env::var_os("GAKU_REVIEW_GAME") {
        state.list_icons=crate::legacy::icons::Cache::load(Path::new(&game));
        if let Some(out)=output {
            // Build only an isolated review cache. Never write into the supplied game.
            state.list_icons.use_review_pixels(out);
            let (ready,total)=state.list_icons.prepare_list_pixels().unwrap();
            println!("review cache {ready}/{total}");
        }
        state.portraits=None;
        let snapshot=state.snapshot.clone();
        state.snapshot["resource_status"]="".into();
        state.snapshot["creation_enabled"]=true.into();
        let mut bodies=vec![];
        let mut heads=vec![];
        let mut presets=vec![];
        for (i,(code,name)) in [("cstm-0053","应援造型"),("cstm-0004","舞台造型"),("cstm-0065","街头造型"),("casl-0000","日常搭配"),("cstm-0093","春日舞台"),("cstm-0185","特别演出服")].iter().enumerate() {
            bodies.push(json!({"character":"amao","id":code,"name":name,"thumbnail":format!("img_cos_amao-{code}_body")}));
            heads.push(json!({"character":"amao","id":code,"name":name,"thumbnail":format!("img_cos_costume_head_amao-{code}_head")}));
            presets.push(json!({"character":"amao","id":code,"name":name,"body":code,"head":code,"builtin":i==0}));
        }
        state.snapshot["bodies"]=bodies.into();
        state.snapshot["heads"]=heads.into();
        state.snapshot["presets"]=presets.into();
        state.render(&ui);
        assert!(ui.get_presets().iter().all(|p|p.body_ready && p.head_ready));
        capture(&window,output,"home-cache",&SIZES,Some(&ui));
        ui.set_version_has_update(true);
        ui.set_version_status("测试版本可用".into());
        ui.set_version_latest_tag("v0.7.1".into());
        capture(&window,None,"home-update",&SIZES,Some(&ui));
        ui.set_version_has_update(false);
        ui.set_version_status("已是最新版本".into());
        let catalog=crate::offline_catalog::load(Path::new(&game));
        if catalog["characters"].as_array().is_some_and(|v|v.len()>10) {
            let original_directory=state.snapshot.clone();
            for field in ["characters","resources","models","bodies","heads"] {
                state.snapshot[field]=catalog[field].clone();
            }
            // Retain the sample presets with their exact local identifiers.
            for preset in state.snapshot["presets"].as_array_mut().unwrap() {
                let code=preset["id"].as_str().unwrap().to_owned();
                preset["body"]=format!("amao-{code}").into();
                preset["head"]=format!("costume_head_amao-{code}").into();
            }
            state.render(&ui);
            let count=ui.get_characters().iter().filter(|r|r.head_ready).count();
            println!("Directory portraits {count}/{}", ui.get_characters().row_count());
            assert!(count>0);
            let index=ui.get_directory_index();
            assert!(index>=0);
            let selection=ui.get_characters().row_data(index as usize).unwrap();
            println!("Selected {} body {} head {} face {} hair {}",selection.label,selection.body_count,selection.head_count,selection.face_count,selection.hair_count);
            assert!(ui.get_detail().contains("amao-cstm-0053"));
            assert!(ui.get_detail().contains("costume_head_amao-cstm-0053"));
            capture(&window,output,"directory",&SIZES,Some(&ui));
            let busiest=ui.get_characters().iter()
                .max_by_key(|r|r.body_count+r.head_count+r.face_count+r.hair_count).unwrap();
            state.act(&ui,"character",&busiest.key);
            assert_eq!(ui.get_character_name(),busiest.label);
            println!("Largest {} body {} head {} face {} hair {}",busiest.label,busiest.body_count,busiest.head_count,busiest.face_count,busiest.hair_count);
            capture(&window,output,"directory-largest",&SIZES,Some(&ui));
            let row=ui.get_person_row();
            let top=ui.get_dir_offset()+ui.get_directory_index() as f32*row;
            assert!(top>= -0.5 && top+row<=ui.get_dir_size()+0.5,"resource counts must stay visible after resize: {top}");
            if let Some(id)=std::env::var_os("GAKU_REVIEW_ACTOR") {
                let who=id.to_string_lossy();
                let saved=crate::offline_presets::load(Path::new(&game)).unwrap();
                let matching=saved.into_iter().filter(|p|p["character"]==who.as_ref()).collect::<Vec<_>>();
                assert!(!matching.is_empty());
                let original=state.snapshot["presets"].take();
                state.snapshot["presets"]=matching.clone().into();
                state.act(&ui,"character",&who);
                let original_notice=ui.get_notice();
                ui.set_notice("人物目录已自动读取 · 场景就绪".into());
                assert_eq!(ui.get_preset_count() as usize,matching.len());
                for (entry,preset) in ui.get_presets().iter().zip(&matching) {
                    assert_eq!(Some(entry.label.as_str()),preset["name"].as_str());
                    assert!(entry.body_ready && entry.head_ready);
                }
                println!("Review {} presets {}",ui.get_character_name(),matching.len());
                capture(&window,output,"saved-presets",&SIZES,Some(&ui));
                let height=ui.get_person_row();
                let neutral=ui.get_characters().iter().find(|r|r.body_count+r.head_count+r.face_count+r.hair_count==0);
                if let Some(empty)=neutral {
                    state.act(&ui,"character",&empty.key);
                    assert!(ui.get_directory_index()>=0);
                    capture(&window,output,"zero-counts",&SIZES[2..],Some(&ui));
                    assert_eq!(height,ui.get_person_row());
                }
                ui.set_notice(original_notice);
                state.snapshot["presets"]=original;
            }
            state.act(&ui,"character",&selection.key);
            capture(&window,None,"directory-restored",&SIZES[2..],Some(&ui));
            let x=ui.get_dir_right()-6.;
            let top=ui.get_dir_top();
            let h=ui.get_dir_size();
            println!("directory rail {x} {top} {h}");
            let press=|x,y|window.dispatch_event(WindowEvent::PointerPressed{position:LogicalPosition::new(x,y),button:PointerEventButton::Left});
            let release=|x,y|window.dispatch_event(WindowEvent::PointerReleased{position:LogicalPosition::new(x,y),button:PointerEventButton::Left});
            press(x,top+10.);
            window.dispatch_event(WindowEvent::PointerMoved{position:LogicalPosition::new(x,top+h-2.)});
            release(x,top+h-2.);
            capture(&window,output,"directory-end",&SIZES[2..],None);
            assert!(ui.get_dir_offset() < -100., "directory drag must move list");
            press(x,top+1.); release(x,top+1.);
            capture(&window,None,"directory-start",&SIZES[2..],None);
            assert!(ui.get_dir_offset().abs()<1., "directory must jump back to top");
            ui.set_search("amao".into()); state.render(&ui);
            assert_eq!(ui.get_characters().row_count(),1);
            capture(&window,output,"directory-search",&SIZES[2..],None);
            ui.set_search("".into()); state.render(&ui);
            press(66.,413.);release(66.,413.);
            assert!(ui.get_settings());
            capture(&window,output,"version-menu",&SIZES,None);
            let update_clicked=Rc::new(std::cell::Cell::new(false));
            let result=update_clicked.clone();
            ui.on_action(move|action,_|result.set(action=="check-update"));
            press(65.,366.);release(65.,366.);
            assert!(update_clicked.get(),"manual update button");
            ui.set_version_checking(true);
            capture(&window,output,"version-checking",&SIZES[2..],None);
            ui.set_version_checking(false);
            ui.set_version_has_update(true);
            capture(&window,output,"version-available",&SIZES[2..],None);
            ui.set_version_has_update(false);
            ui.set_version_error(true);
            ui.set_version_status("等待 GitHub 响应超时或连接中断。".into());
            capture(&window,output,"version-error",&SIZES[2..],None);
            press(530.,395.);release(530.,395.);
            assert!(!ui.get_settings());
            ui.set_version_error(false);
            ui.set_version_status("".into());
            state.snapshot=original_directory;
            state.render(&ui);
        }
        // Reuse the actual cached head/body pairs under distinct preset keys.
        let originals=rows(&state.snapshot,"presets");
        state.snapshot["presets"]=(0..(super::PAGE * 7)).map(|i|{
            let mut preset=originals[i%originals.len()].clone();
            preset["id"]=format!("review-{i}").into();
            preset
        }).collect::<Vec<_>>().into();
        state.render(&ui);
        let start=std::time::Instant::now();
        for turn in 0..60 {
            let forward=turn%12<6;
            state.act(&ui,"preset-page",if forward {"1"} else {"-1"});
            let page=if forward {turn%12+1} else {11-turn%12};
            assert!(ui.get_preset_paged());
            assert_eq!(ui.get_presets().row_count(),super::PAGE);
            for (slot,p) in ui.get_presets().iter().enumerate(){
                assert_eq!(p.key.as_str(),format!("review-{}",page*super::PAGE+slot));
                assert!(p.body_ready && p.head_ready);
            }
            if turn==5 {capture(&window,output,"home-pages",&SIZES[2..],Some(&ui));}
        }
        println!("60 consecutive page actions, page data and thumbnails checked in {:?}",start.elapsed());
        state.snapshot=snapshot;
        state.render(&ui);
    }
    state.act(&ui, "edit", "");
    state.render(&ui);
    assert_eq!(ui.get_page(), 4);
    capture(&window, output, "preset-edit", &SIZES, Some(&ui));
    {
        let (tx,rx)=mpsc::sync_channel(8);
        let mut edit=State{tx:Some(tx),character:"a".into(),preset:"custom".into(),
            snapshot:json!({"writable":true,"characters":[{"id":"a"},{"id":"b"}],
            "bodies":[{"id":"a-cstm-0000","character":"a"}],
            "heads":[{"id":"default","character":"a","face_resource":"mdl_chr_a-base-0000_face"},
                     {"id":"other","character":"b","face_resource":"mdl_chr_b-base-0000_face"}],
            "presets":[{"builtin":true,"body":"a-cstm-0000","head":"default"},
                       {"id":"custom","body":"a-cstm-0000","head":"other","character":"a","headPermille":1075}]}),
            ..Default::default()};
        edit.act(&ui,"edit","");
        edit.render(&ui);
        assert!(ui.get_cross() && ui.get_save_ready());
        assert_eq!(ui.get_head_size(),1075);
        edit.act(&ui,"measure-head","");
        let super::Work::Measure(ticket,sources)=rx.try_recv().unwrap() else{panic!()};
        assert_eq!(sources,["mdl_chr_a-cstm-0000_body","mdl_chr_b-base-0000_face","mdl_chr_a-base-0000_face"]);
        edit.act(&ui,"head","default");
        assert_ne!(edit.measure_ticket,ticket);
        assert_eq!(ui.get_head_size(),1000);
        assert!(!ui.get_measuring());
        ui.set_head_size(1055);
        edit.act(&ui,"save","");
        let super::Work::Command(request)=rx.try_recv().unwrap() else{panic!()};
        assert_eq!(request["preset"]["headPermille"],1055);
        edit.act(&ui,"new","");
    }
    // Exercise the same gallery and preset submission used by a pre-release costume.
    if let Some(root)=std::env::var_os("GAKU_REVIEW_MODEL_FIXTURE") {
        let dir=PathBuf::from(root);
        let (tx,rx)=mpsc::sync_channel(8);
        let mut catalog=crate::model_parts::Catalog::default();
        catalog.replace(serde_json::from_slice(&fs::read(dir.join("parts.json")).unwrap()).unwrap());
        let snapshot=serde_json::from_slice::<Value>(&fs::read(dir.join("snapshot.json")).unwrap()).unwrap();
        let mut edit=State{tx:Some(tx),snapshot:catalog.merge(&snapshot,&Value::Null),
            character:"hmsz".into(),list_icons:crate::legacy::icons::Cache::load(&dir),..Default::default()};
        edit.list_icons.use_review_pixels(output.unwrap());
        edit.list_icons.prepare_list_pixels().unwrap();
        if dir.join("GakuLoader/Cache/gakuactors/model-icons/portraits-v1.json").exists(){
            ui.set_page(0);
            edit.act(&ui,"character","andk");
            edit.render(&ui);
            assert!(ui.get_characters().iter().any(|r|r.key=="andk" && r.head_ready));
            assert!(!ui.get_portrait_only());
            capture(&window,output,"portrait-andk",&SIZES[2..],Some(&ui));
            ui.set_search("prkr".into());
            edit.act(&ui,"character","prkr");
            edit.render(&ui);
            assert!(ui.get_portrait_only());
            assert!(ui.get_characters().iter().any(|r|r.key=="prkr" && r.head_ready));
            capture(&window,output,"portrait-prkr",&SIZES[2..],Some(&ui));
            ui.set_search("".into());
            edit.act(&ui,"character","hmsz");
        }
        edit.act(&ui,"new","");
        ui.set_model_filter(1);
        edit.act(&ui,"body","hmsz-cstm-0167");
        edit.render(&ui);
        assert_eq!(ui.get_bodies().row_count(),2);
        assert_eq!(ui.get_heads().row_count(),2);
        assert!(ui.get_bodies().row_data(0).unwrap().body_ready);
        assert!(ui.get_heads().row_data(0).unwrap().body_ready);
        assert_eq!(edit.head,"costume_head_hmsz-cstm-0167");
        assert!(ui.get_save_ready() && ui.get_parts_ready());
        capture(&window,output,"preview-costume",&SIZES,Some(&ui));
        edit.act(&ui,"prepare-parts","");
        let super::Work::PrepareParts(names)=rx.try_recv().unwrap() else{panic!()};
        assert_eq!(names[1],"mdl_chr_hmsz-base-0000_face");
        edit.act(&ui,"save","");
        let super::Work::Command(req)=rx.try_recv().unwrap() else{panic!()};
        for (i,k) in ["bodyAsset","faceAsset","hairAsset"].iter().enumerate(){
            assert_eq!(req["preset"][*k],names[i]);
        }
        assert_eq!(req["preset"]["body"],"");
        ui.set_model_filter(0);
        ui.set_parts_busy(false);
    }
    state.actor = key(&fixture["actors"][0]);
    state.act(&ui, "nav", "1");
    assert_eq!(ui.get_stage_markers().row_count(), 3);
    capture(&window, output, "scene-actors", &SIZES, Some(&ui));
    state.act(&ui, "nav", "2");
    let resources = rows(&state.snapshot,"scene_resources");
    state.act(&ui, "resource", &key(&resources[2]));
    let moving_box = resources.iter().find(|row| row["name"] == "移动箱").unwrap();
    state.act(&ui, "tree-toggle", &key(moving_box));
    assert!(ui.get_note_writable());
    ui.set_resource_note("副歌背景装饰".into());
    assert_eq!(ui.get_asset_name(), "背景飘带");
    assert!(ui.get_moving_assets().row_count() > 2);
    capture(&window, output, "scene-props", &SIZES, Some(&ui));
    let original = state.snapshot["scene_resources"].clone();
    let mut large = resources.clone();
    large.extend((20..3020).map(|id| json!({
        "kind":4,"scene":10,"instance":id,"name":format!("场景节点 {id}"),"generation":1,"active":true
    })));
    state.act(&ui, "nav", "0");
    state.snapshot["scene_resources"] = large.into();
    state.act(&ui, "nav", "2");
    assert!(ui.get_fixed_assets().row_count() >= 3000);
    capture(&window, None, "scene-props-large", &SIZES[..1], Some(&ui));
    state.snapshot["scene_resources"] = original;

    state.snapshot["resource_enabled"] = false.into();
    state.snapshot["in_live"] = false.into();
    state.snapshot["admitted"] = false.into();
    state.render(&ui);
    capture(&window, output, "scene-props-readonly", &SIZES[..1], Some(&ui));
    state.act(&ui, "nav", "5");
    assert_eq!(ui.get_page(),0, "obsolete photography page must return to presets");
    ui.set_library_mode(true);
    ui.set_library_status("资源库已连接".into());
    ui.set_library_manifest("示例清单".into());
    ui.set_library_running(2);
    ui.set_library_selection("已选择 1 项资源".into());
    ui.set_library_selected(model(vec![Entry { label:"初始演出服".into(),..Default::default() }]));
    ui.set_library_plan("2 个文件 · 3.5 MiB\n依赖完整，可以开始处理。".into());
    ui.set_library_can_plan(true);
    ui.set_library_can_submit(true);
    ui.set_library_page("1 / 1 · 2 项".into());
    ui.set_library_resources(model(vec![
        Entry { label:"初始演出服".into(), selected:true, tags:"模型部件".into(), detail:"已缓存 · 2 个依赖".into(), ..Default::default() },
        Entry { label:"舞台背景".into(), tags:"舞台与场景".into(), detail:"1 个依赖".into(), ..Default::default() },
    ]));
    capture(&window, output, "resource-library", &SIZES, None);
    let long_id="mdl_chr_hski-cstm-0123_body_material_accessory_ribbon_variant_0001";
    ui.set_library_selected(model(vec![Entry{label:long_id.into(),..Default::default()}]));
    ui.set_library_resources(model(vec![
        Entry{label:long_id.into(),tags:"花海咲季 · 衣装 · 配饰 · 材质 · 纹理 · 舞台演出资源".into(),
              detail:"已缓存 · 依赖 12 项 · 32.4 MiB".into(),selected:true,..Default::default()},
        Entry{label:"舞台背景".into(),tags:"舞台与场景".into(),detail:"1 个依赖".into(),..Default::default()}
    ]));
    capture(&window,output,"resource-names",&SIZES,None);
    ui.set_library_jobs(model(vec![Entry{label:long_id.into(),detail:"处理完成 · 1/1 · 已保存".into(),selected:true,..Default::default()}]));
    ui.set_library_job_detail(format!("已完成\n{long_id}\n3.5 MiB").into());
    ui.set_library_show_tasks(true);
    capture(&window,output,"resource-tasks",&SIZES,None);
    ui.hide().unwrap();
    drop(ui);
    let music = crate::music_window::visual_fixture();
    music.show().unwrap();
    capture(&window, output, "music", &[("wide", 1280, 800, 1.0), ("compact-dpi150", 1560, 990, 1.5)], None);
    music.hide().unwrap();
}
