//! Visual review for the same Slint window and snapshot projection as the shipped desktop.
use super::{key, model, rows, Entry, Manager, State};
use serde_json::{json, Value};
use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType};
use slint::platform::{Platform, PlatformError, WindowAdapter, WindowEvent};
use slint::{ComponentHandle, Model, PhysicalSize, Rgb8Pixel};
use std::{fs, path::Path, path::PathBuf, rc::Rc, sync::mpsc};

struct ReviewPlatform(Rc<MinimalSoftwareWindow>);

type UiTask=Box<dyn FnOnce()+Send>;
struct PreviewEvents(mpsc::Sender<UiTask>);
impl slint::platform::EventLoopProxy for PreviewEvents {
    fn quit_event_loop(&self)->Result<(),slint::EventLoopError>{Ok(())}
    fn invoke_from_event_loop(&self,task:UiTask)->Result<(),slint::EventLoopError>{
        let _=self.0.send(task);
        Ok(())
    }
}
struct PreviewWindow(Rc<MinimalSoftwareWindow>,mpsc::Sender<UiTask>);
impl Platform for PreviewWindow {
    fn create_window_adapter(&self)->Result<Rc<dyn WindowAdapter>,PlatformError>{Ok(self.0.clone())}
    fn new_event_loop_proxy(&self)->Option<Box<dyn slint::platform::EventLoopProxy>>{
        Some(Box::new(PreviewEvents(self.1.clone())))
    }
}

// Real renderer, fixture library and two presets. No scene or card mutations.
#[test]
#[ignore]
fn native_wardrobe_preview(){
    use super::inline_preview::refresh;
    let (tx,rx)=mpsc::channel::<UiTask>();
    let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(PreviewWindow(window.clone(),tx))).unwrap();
    crate::music_window::platform::configure_font_fallback();
    let ui=Manager::new().unwrap();
    ui.show().unwrap();
    let fixture:Value=serde_json::from_slice(&fs::read(std::env::var_os("ACTORS_TEST_INLINE").unwrap()).unwrap()).unwrap();
    let out=std::env::var_os("GAKUACTORS_VISUAL_OUTPUT").map(PathBuf::from);
    ui.set_mix_data(fixture.to_string().into());
    super::outfit::init(&ui,vec![],super::outfit::cards(),"");
    assert!(ui.get_inline_enabled()&&ui.get_wear_mode());
    let frame=||{
        refresh(&ui,&fixture);
        rx.recv_timeout(std::time::Duration::from_secs(45)).expect("renderer timed out")();
        assert!(ui.get_inline_note().is_empty(),"{}",ui.get_inline_note());
        ui.get_inline_image().to_rgb8().unwrap().as_bytes().to_vec()
    };
    let first=frame();
    ui.set_closet_tab(1);
    for i in 0..4{super::outfit::pick_accessory(&ui,&format!("{i}:1"));}
    assert_eq!(super::outfit::mask(&ui),15);
    let dressed=frame();
    assert!(first!=dressed);
    capture(&window,out.as_deref(),"accessories",&SIZES,None);
    ui.set_closet_tab(0);
    ui.set_mix_size(1150);
    assert!(dressed!=frame());
    capture(&window,out.as_deref(),"native",&SIZES,None);
    ui.set_preview_cpu(true);
    let cpu=frame();
    assert!(ui.get_preview_software());
    ui.set_mix_size(900);
    assert!(cpu!=frame());
    ui.set_outfit_open(false);
    refresh(&ui,&fixture);
}

#[test]
#[ignore = "requires isolated test library and game resources"]
fn inline_dressing_room(){
    use super::inline_preview::{camera,refresh};
    let (tx,rx)=mpsc::channel::<UiTask>();
    let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(PreviewWindow(window.clone(),tx))).unwrap();
    crate::music_window::platform::configure_font_fallback();
    let ui=Manager::new().unwrap();
    ui.set_page(5);
    ui.show().unwrap();
    let fixture:Value=serde_json::from_slice(&fs::read(std::env::var_os("ACTORS_TEST_INLINE").unwrap()).unwrap()).unwrap();
    let out=std::env::var_os("GAKUACTORS_VISUAL_OUTPUT").map(PathBuf::from);
    ui.set_mix_data(fixture.to_string().into());
    super::outfit::init(&ui,rows(&fixture,"people"),super::outfit::cards(),fixture["card"].as_str().unwrap());
    let bases=ui.get_mix_bases();
    let index=|label:&str|(0..bases.row_count()).find(|i|bases.row_data(*i).unwrap().as_str().contains(label)).unwrap() as i32;
    ui.set_mix_base(index("樋口圆香"));
    super::outfit::select_base(&ui);
    assert!(ui.get_inline_enabled());
    let receive=||{
        // A queued task for a superseded selection intentionally leaves the
        // image untouched. Wait for a published frame, including equal pixels.
        let prior=ui.get_inline_image();
        let deadline=std::time::Instant::now()+std::time::Duration::from_secs(35);
        loop {
            rx.recv_timeout(deadline.saturating_duration_since(std::time::Instant::now())).expect("renderer timed out")();
            if !ui.get_inline_note().is_empty() || ui.get_inline_image()!=prior {break}
        }
        assert!(ui.get_inline_note().is_empty(),"{}",ui.get_inline_note());
        let image=ui.get_inline_image();
        assert_eq!(image.size().width,400);
        image.to_rgb8().unwrap().as_bytes().to_vec()
    };
    let pick=|i|{
        ui.set_outfit_preset(i);
        super::wardrobe::action(&ui,"outfit-preset","");
        refresh(&ui,&fixture);
    };
    pick(1);
    let front=receive();
    capture(&window,out.as_deref(),"inline",&SIZES,None);
    ui.set_cross_parts(true);
    ui.set_closet_tab(1);
    capture(&window,out.as_deref(),"cross-accessories",&SIZES,None);
    ui.set_cross_parts(false);
    ui.set_closet_tab(0);
    // capture ends at 880x440. Exercise the actual TouchArea, including
    // right-button state (Slint's pressed property only tracks left clicks).
    use slint::{LogicalPosition,platform::PointerEventButton};
    ui.on_inline_move(camera);
    let position=LogicalPosition::new(170.,190.);
    let drag=|button|{
        window.dispatch_event(WindowEvent::PointerPressed{position,button});
        let position=LogicalPosition::new(215.,215.);
        window.dispatch_event(WindowEvent::PointerMoved{position});
        window.dispatch_event(WindowEvent::PointerReleased{position,button});
        receive()
    };
    let spun=drag(PointerEventButton::Left);
    assert!(spun!=front);
    let panned=drag(PointerEventButton::Right);
    assert!(panned!=spun);
    window.dispatch_event(WindowEvent::PointerScrolled{position,delta_x:0.,delta_y:120.});
    let turned=receive();
    assert!(turned!=panned);
    for _ in 0..10{pick(2);pick(1);}
    assert!(turned==receive());
    pick(2);
    assert!(turned!=receive());
    camera(0.,0.,4);
    let second=receive();
    assert!(second!=front);
    super::outfit::switch_kind(&ui,true);
    let bases=ui.get_mix_bases();
    let index=|label:&str|(0..bases.row_count()).find(|i|bases.row_data(*i).unwrap().as_str().contains(label)).unwrap() as i32;
    ui.set_mix_base(index("花海咲季"));
    super::outfit::select_base(&ui);
    assert_eq!(super::outfit::mask(&ui),29);
    let command=super::outfit::spawn(&ui,&json!(-7),"").unwrap();
    assert_eq!(command["action"],"spawn_outfit");
    assert_eq!(command["wear_mask"],29);
    assert_eq!(command["external_id"],fixture["card"]);
    assert_eq!(command["preset_id"],fixture["presets"][0]["id"]);
    refresh(&ui,&fixture);
    let worn=receive();
    capture(&window,out.as_deref(),"inline-native",&SIZES,None);
    if std::env::var_os("ACTORS_TEST_SAVE").is_some(){
        let _=super::outfit::save(&ui);
        ui.set_mix_saved_index(1);
        super::outfit::switch_kind(&ui,false);
        let bases=ui.get_mix_bases();
        let ext_index=|label:&str|(0..bases.row_count()).find(|i|bases.row_data(*i).unwrap().as_str().contains(label)).unwrap() as i32;
        ui.set_mix_base(ext_index("樋口圆香"));
        super::outfit::select_base(&ui);
        assert!(super::outfit::restore(&ui).is_err());
        super::outfit::switch_kind(&ui,true);
        let bases=ui.get_mix_bases();
        let nat_index=|label:&str|(0..bases.row_count()).find(|i|bases.row_data(*i).unwrap().as_str().contains(label)).unwrap() as i32;
        ui.set_mix_base(nat_index("花海咲季"));
        super::outfit::select_base(&ui);
        ui.set_mix_saved_index(1);
        super::outfit::restore(&ui).unwrap();
        assert_eq!(command,super::outfit::spawn(&ui,&json!(-7),"").unwrap());
    }
    ui.set_wear_head(false);
    refresh(&ui,&fixture);
    assert!(worn!=receive());
    ui.set_mix_replace(false);
    refresh(&ui,&fixture);
    let plain=receive();
    assert!(worn!=plain);
    if std::env::var_os("ACTORS_TEST_HEAD").is_some(){
        ui.set_mix_donor(0);
        super::outfit::donor(&ui);
        let catalog:Value=serde_json::from_str(ui.get_mix_data().as_str()).unwrap();
        let find=|slot:&str,part:&str|1+rows(&catalog,slot).iter().position(|c|
            super::s(c,"id").contains(part)).unwrap() as i32;
        ui.set_mix_face(find("faces","321009"));
        ui.set_mix_hair(find("hairs","2221_24"));
        ui.set_mix_size(1100);
        let dressed=super::outfit::spawn(&ui,&json!(-7),"").unwrap();
        assert_eq!(dressed["wear_mask"],192);
        assert_eq!(dressed["headPermille"],1100);
        assert_ne!(dressed["face_card"],dressed["hair_card"]);
        refresh(&ui,&fixture);
        let mixed=receive();
        assert!(mixed!=plain);
        capture(&window,out.as_deref(),"mixed-head",&SIZES,None);
        ui.set_mix_size(950);
        refresh(&ui,&fixture);
        assert!(mixed!=receive());
        ui.set_mix_size(1100);
        super::outfit::save(&ui).unwrap();
        ui.set_mix_saved_index((ui.get_mix_saved().row_count()-1) as i32);
        ui.set_mix_face(0);ui.set_mix_hair(0);
        super::outfit::restore(&ui).unwrap();
        assert_eq!(dressed,super::outfit::spawn(&ui,&json!(-7),"").unwrap());
    }
    ui.set_mix_base(index("秦谷美铃"));
    super::outfit::select_base(&ui);
    refresh(&ui,&fixture);
    assert!(worn!=receive());
    ui.set_outfit_open(false);
    refresh(&ui,&fixture);
    assert_eq!(ui.get_inline_image().size().width,0);
    ui.hide().unwrap();
}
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
    let (nav, directory) = if size == "compact" { (148.0, 192.0) } else { (198.0, 248.0) };
    assert!((ui.get_review_nav_width() - nav).abs() < 2.0, "{size}: navigation width changed ({})", ui.get_review_nav_width());
    assert!((ui.get_review_home_directory_width() - directory).abs() < 2.0, "{size}: vertical directory width changed ({})", ui.get_review_home_directory_width());
    let header_y = ui.get_review_header_action_y();
    assert!((5.0..=16.0).contains(&header_y), "{size}: command bar buttons are off center (y = {header_y})");
}

// Check the lower studio panel surface extends cleanly toward the bottom edge.
fn verify_empty_panel(pixels: &[Rgb8Pixel], width: u32, height: u32, scale: f32, size: &str) {
    let x = width * 2 / 3;
    let bottom = ((height / 2)..height).rev().find(|&y| {
        let p = pixels[(y * width + x) as usize];
        (p.r, p.g, p.b) == (28, 31, 38)
    }).unwrap_or_else(|| panic!("{size}: no lower studio panel surface at {x}"));
    let margin = height.saturating_sub(bottom);
    assert!(margin <= (24.0 * scale) as u32, "{size}: excessive bottom gap ({margin}px)");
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
                // Check the actual navigation hit target in the studio rail, including its bottom edge.
                let y=if size_name=="compact" {163.0} else {252.0};
                let row=if size_name=="compact" {31.} else {38.};
                assert!(y>44. && y+row<=height as f32/scale,"{name}: music entry outside window at {y}");
                let called=Rc::new(std::cell::Cell::new(false));
                let result=called.clone();
                ui.on_action(move |action,_| result.set(action=="music"));
                for point in [y+2.,y+row/2.,y+row-2.] {
                called.set(false);
                let position=LogicalPosition::new(72.,point);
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
#[ignore = "isolated software window, run separately"]
fn face_tuning_preview() {
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(ReviewPlatform(window.clone()))).unwrap();
    crate::music_window::platform::configure_font_fallback();
    let ui = Manager::new().unwrap();
    let mut fixture: Value = serde_json::from_str(include_str!("../../tests/visual-fixtures/night-workspace.json")).unwrap();
    for name in ["runtime", "admitted", "in_live", "playing"] {
        fixture[name] = true.into();
    }
    fixture["actors"][0]["owned"] = true.into();
    fixture["actors"][0]["name"] = "SCSP · 测试人物".into();
    fixture["face_tuning"] = json!([{"scene":10, "instance":100, "generation":8, "base":128,
        "shade":1, "initial_base":128, "initial_shade":1}]);
    let (tx, rx) = mpsc::sync_channel(32);
    let mut state = State { snapshot: fixture, tx: Some(tx), connected: true, ..Default::default() };
    state.act(&ui, "nav", "1");
    state.act(&ui, "actor", &key(&state.snapshot["actors"][0]));
    ui.show().unwrap();
    assert!(ui.get_face_tuning_ready() && ui.get_face_enabled());
    let command = || {
        let super::Work::Command(req) = rx.try_recv().unwrap() else { panic!("expected face command") };
        assert_eq!(req["generation"], 8);
        assert_eq!(req["instance"], 100);
        assert_eq!(req["action"], "face_tune");
        req
    };
    for n in [128, 160, 205, 188] {
        state.act(&ui, "face", &n.to_string());
        let req = command();
        assert_eq!(req["base"], n);
        assert_eq!(req["save"], false);
        state.render(&ui);
        assert_eq!(ui.get_face_base(), n as f32);
    }
    let output = std::env::var_os("GAKUACTORS_VISUAL_OUTPUT").map(PathBuf::from);
    if let Some(dir) = &output { fs::create_dir_all(dir).unwrap(); }
    capture(&window, output.as_deref(), "face", &SIZES, None);
    ui.set_face_strength(50.);
    state.act(&ui, "face", "preview");
    assert_eq!(command()["shade"], 0.5);
    for (op, expected) in [("+", 189), ("-", 188)] {
        state.act(&ui, "face", op);
        assert_eq!(command()["base"], expected);
    }
    state.act(&ui, "face", "save");
    let save = command();
    assert_eq!(save["save"], true);
    assert_eq!(save["shade"], 0.5);
    state.snapshot["face_ack"] = save["serial"].clone();
    state.snapshot["face_tuning"][0]["base"] = 205.into();
    state.render(&ui);
    assert_eq!(ui.get_face_base(), 205.);
    state.act(&ui, "face", "reset");
    let reset = command();
    assert_eq!(reset["base"], 128);
    assert_eq!(reset["shade"], 1.);
    assert_eq!(reset["save"], false);
    state.snapshot["face_tuning"][0]["generation"] = 9.into();
    state.render(&ui);
    assert_eq!(ui.get_face_base(), 205.);
    state.act(&ui, "actor", &key(&state.snapshot["actors"][1]));
    assert!(!ui.get_face_tuning_ready());
    state.act(&ui, "face", "save");
    assert!(rx.try_recv().is_err());
    ui.hide().unwrap();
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
    let position = LogicalPosition::new(80.0, 24.0);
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
    assert_eq!(ui.get_stage_markers().row_count(), 3);
    assert!(!ui.get_selection().is_empty(), "preset selection stays intact");
    assert!(!ui.get_actor_selection().is_empty(), "scene actor selection auto-populates alongside presets");
    ui.set_version_status("已是最新版本".into());
    capture(&window, output, "home-populated", &SIZES, Some(&ui));
    // Verify always-visible bottom-left Version Update Card states (update available & error).
    ui.set_version_has_update(true);
    ui.set_version_latest_tag("v1.1.0".into());
    ui.set_version_status("发现新版本 v1.1.0".into());
    capture(&window, output, "home-update-available", &[SIZES[0], SIZES[2]], Some(&ui));
    ui.set_version_has_update(false);
    ui.set_version_error(true);
    ui.set_version_status("GitHub 连接超时，请稍后重试".into());
    capture(&window, output, "home-update-error", &SIZES[..1], Some(&ui));
    ui.set_version_error(false);
    ui.set_version_status("已是最新版本".into());
    // Verify preset filtering (全部 / 内置 / 自定义) and top-right tools popover.
    ui.set_preset_filter(1);
    state.act(&ui, "preset-filter", "1");
    assert_eq!(ui.get_preset_count(), 1);
    ui.set_preset_filter(2);
    state.act(&ui, "preset-filter", "2");
    assert_eq!(ui.get_preset_count(), 2);
    state.act(&ui, "clear-preset-filter", "");
    assert_eq!(ui.get_preset_count(), 3);
    ui.set_tools_menu(true);
    capture(&window, output, "home-tools-menu", &SIZES[..1], None);
    ui.set_tools_menu(false);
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
            ui.set_search("amao".into()); state.render(&ui);
            assert_eq!(ui.get_characters().row_count(),1);
            capture(&window,output,"directory-search",&SIZES[2..],None);
            ui.set_search("".into()); state.render(&ui);
            ui.set_version_checking(true);
            capture(&window,output,"version-checking",&SIZES[2..],None);
            ui.set_version_checking(false);
            ui.set_version_has_update(true);
            capture(&window,output,"version-available",&SIZES[2..],None);
            ui.set_version_has_update(false);
            ui.set_version_error(true);
            ui.set_version_status("等待 GitHub 响应超时或连接中断。".into());
            capture(&window,output,"version-error",&SIZES[2..],None);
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
    let actor_key = key(&fixture["actors"][0]);
    state.act(&ui, "nav", "1");
    assert_eq!(ui.get_page(), 0, "scene actors now opens inside the unified presets workspace");
    assert_eq!(ui.get_inspector_tab(), 1);
    assert!(ui.get_scene_dock_open());
    state.act(&ui, "actor", &actor_key);
    assert_eq!(ui.get_stage_markers().row_count(), 3);
    assert_eq!(ui.get_actor_selection(), fixture["actors"][0]["name"].as_str().unwrap());
    assert!(!ui.get_selection().is_empty(), "selecting a scene actor must preserve preset selection");
    // Verify live controller-style actor names map to character display name + subtitle, and co-located resource handoff renders cleanly.
    let saved_actors = state.snapshot["actors"].clone();
    let saved_res_enabled = state.snapshot["resource_enabled"].clone();
    state.snapshot["actors"][0]["name"] = "fktn | CampusActorController(Clone)".into();
    state.snapshot["actors"][1]["name"] = "hski | CampusActorController(Clone)".into();
    state.snapshot["actors"][2]["name"] = "ttmr | CampusActorController(Clone)".into();
    state.snapshot["resource_enabled"] = false.into();
    state.render(&ui);
    assert_eq!(ui.get_actor_selection(), "藤田琴音");
    assert_eq!(ui.get_actor_object_name(), "fktn | CampusActorController(Clone)");
    assert!(!ui.get_can_hide());
    capture(&window, output, "scene-actors", &SIZES, Some(&ui));
    state.snapshot["actors"] = saved_actors;
    state.snapshot["resource_enabled"] = saved_res_enabled;
    state.render(&ui);
    ui.set_map_large(true);
    capture(&window, output, "scene-actors-map", &SIZES[..1], Some(&ui));
    ui.set_map_large(false);
    // Verify 1-click reference sync from Scene Control back to Preset Spawn tab.
    let second_actor_key = key(&fixture["actors"][1]);
    state.act(&ui, "actor", &second_actor_key);
    state.act(&ui, "use-as-reference", "");
    assert_eq!(ui.get_inspector_tab(), 0);
    assert_eq!(ui.get_reference_index(), 1);
    // Capture adapted External Models studio (page == 5) with 3-column directory + outfit grid + right detail.
    ui.set_page(5);
    ui.set_scene_dock_open(false);
    ui.set_ext_source(0);
    ui.set_pmx_view(false);
    ui.set_ext_people_total(3);
    ui.set_ext_person_index(0);
    ui.set_ext_person_key("fbx:闪耀色彩:樋口圆香".into());
    ui.set_ext_person_name("樋口圆香".into());
    ui.set_ext_person_source("闪耀色彩".into());
    ui.set_ext_person_scsp(true);
    ui.set_ext_people(model(vec![
        Entry { key: "fbx:闪耀色彩:樋口圆香".into(), label: "樋口圆香".into(), tags: "闪耀色彩".into(), detail: "闪耀色彩 · 3 套".into(), body_count: 3, can_wardrobe: true, can_tryon: true, selected: true, ..Default::default() },
        Entry { key: "pmx:PMX:星夜歌姬".into(), label: "星夜歌姬".into(), tags: "PMX".into(), detail: "PMX · 1 套".into(), body_count: 1, is_pmx: true, ..Default::default() },
        Entry { key: "fbx:赛马娘:东海帝王".into(), label: "东海帝王".into(), tags: "赛马娘".into(), detail: "赛马娘 · 1 套".into(), body_count: 1, can_tryon: true, ..Default::default() },
    ]));
    ui.set_ext_groups(Rc::new(slint::VecModel::from(vec![
        slint::SharedString::from("全部来源"),
        slint::SharedString::from("闪耀色彩"),
        slint::SharedString::from("赛马娘"),
        slint::SharedString::from("PMX"),
    ])).into());
    ui.set_ext_group(0);
    ui.set_ext_presets(Rc::new(slint::VecModel::from(vec![
        slint::SharedString::from("有村麻央 · 初始演出服"),
        slint::SharedString::from("花海咲季 · 舞台造型"),
    ])).into());
    ui.set_ext_preset(0);
    ui.set_ext_carrier_name("有村麻央 · 初始演出服".into());
    ui.set_ext_total(3);
    ui.set_ext_index(0);
    ui.set_external_models(model(vec![
        Entry { key: "ext-a".into(), label: "服装 2826".into(), tags: "闪耀色彩".into(), detail: "发型 020 · 头饰 · 耳饰 · 妆容".into(), avatar: "FBX · 18 组网格 · 164 个骨骼\nSCSP.fbx".into(), body_ready: true, can_wardrobe: true, can_tryon: true, selected: true, ..Default::default() },
        Entry { key: "ext-b".into(), label: "服装 0048".into(), tags: "闪耀色彩".into(), detail: "发型 001 · 头饰 · 耳饰".into(), avatar: "FBX · 14 组网格 · 150 个骨骼\nSCSP.fbx".into(), body_ready: true, can_wardrobe: true, can_tryon: true, set_message: "可补全配套配饰，保留当前搭配".into(), set_code: "scsp_m_dress_0048".into(), ..Default::default() },
        Entry { key: "ext-c".into(), label: "服装 0024".into(), tags: "闪耀色彩".into(), detail: "标准套装".into(), avatar: "FBX · 12 组网格 · 148 个骨骼\nSCSP.fbx".into(), body_ready: true, can_wardrobe: true, can_tryon: true, ..Default::default() },
    ]));
    capture(&window, output, "external-studio", &[SIZES[0], SIZES[2]], Some(&ui));
    ui.set_ext_import_menu(true);
    capture(&window, output, "external-import-menu", &[SIZES[0]], None);
    ui.set_ext_import_menu(false);
    state.snapshot["admitted"] = false.into();
    state.render(&ui);
    capture(&window, output, "external-offline", &[SIZES[0], SIZES[2]], Some(&ui));
    state.snapshot["admitted"] = true.into();
    state.render(&ui);
    ui.set_ext_busy(true);
    ui.set_import_title("导入 PMX　2 / 3".into());
    ui.set_import_detail("适配骨骼与蒙皮".into());
    ui.set_import_fraction(0.45);
    ui.set_import_seconds(12);
    capture(&window, output, "external-progress", &[SIZES[0], SIZES[2]], Some(&ui));
    ui.set_ext_busy(false);
    ui.set_import_failed(true);
    ui.set_import_title("部分模型导入失败".into());
    ui.set_import_detail("通过 2 个，失败 1 个　模型缺少骨骼".into());
    ui.set_import_fraction(1.);
    capture(&window, output, "external-result", &[SIZES[0]], Some(&ui));
    ui.set_import_title("".into());
    ui.set_import_failed(false);
    ui.set_pmx_view(false);
    ui.set_ext_total(0);
    ui.set_external_models(model(vec![]));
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

#[test]
#[ignore = "isolated software window, run separately"]
fn outfit_editor() {
    let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(ReviewPlatform(window.clone()))).unwrap();
    crate::music_window::platform::configure_font_fallback();
    let ui=Manager::new().unwrap();
    ui.set_page(5);
    ui.show().unwrap();
    let person=json!({"name":"示例人物","actor":"21",
        "presets":[{"id":"set","label":"套装 321009","parts":{"head":"a","dress":"b","hair":"h2","headwear":"c"}}],
        "slots":[{"name":"头部","key":"head","choices":[{"id":"a","label":"21"}]},
                 {"name":"服饰","key":"dress","choices":[{"id":"b","label":"2826_21mdnm_00"}]},
                 {"name":"发型","key":"hair","choices":[{"id":"h1","label":"默认发型"},{"id":"h2","label":"发型 020"}]},
                 {"name":"发饰","key":"headwear","choices":[{"id":"","label":"不佩戴"},{"id":"c","label":"02826_21mdnm_00_21"}]}]});
    super::wardrobe::show(&ui,vec![person.clone()]);
    ui.set_outfit_preset(1);
    super::wardrobe::action(&ui,"outfit-preset","");
    let out=std::env::var_os("GAKUACTORS_VISUAL_OUTPUT").map(PathBuf::from);
    capture(&window,out.as_deref(),"outfit",&SIZES,None);
    {
        let prev_inline = ui.get_inline_enabled();
        let prev_orbit = ui.get_orbit_installed();
        let prev_bases = ui.get_mix_bases();
        let prev_btags = ui.get_base_tags();
        let prev_ptags = ui.get_preset_tags();
        ui.set_inline_enabled(true);
        ui.set_orbit_installed(true);
        ui.set_mix_bases(super::strings(vec!["桶口圆香".into(), "大崎甘奈".into()]));
        ui.set_base_tags(super::strings(vec!["SCSP".into(), "SCSP".into()]));
        ui.set_mix_base(0);
        ui.set_source_name("桶口圆香".into());
        ui.set_preset_tags(super::strings(vec!["".into(), "原套装".into()]));
        capture(&window,out.as_deref(),"outfit-inline",&SIZES,None);
        ui.set_inline_enabled(prev_inline);
        ui.set_orbit_installed(prev_orbit);
        ui.set_mix_bases(prev_bases);
        ui.set_base_tags(prev_btags);
        ui.set_preset_tags(prev_ptags);
    }
    if let Some(path)=std::env::var_os("ACTORS_TEST_TRYON"){
        let req=serde_json::from_slice(&std::fs::read(path).unwrap()).unwrap();
        let frames=super::wardrobe::render_preview(&req).unwrap();
        assert_eq!(frames.len(),16);
        ui.set_tryon_installed(true);
        ui.set_tryon_frames(super::model(frames.into_iter().map(|rgba|{
            super::Image::from_rgba8(slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(
                rgba.as_raw(),rgba.width(),rgba.height()))
        }).collect()));
        capture(&window,out.as_deref(),"tryon",&SIZES,None);
        ui.set_tryon_angle(3);
        ui.set_tryon_head(true);
        capture(&window,out.as_deref(),"tryon-head",&SIZES,None);
    }
    assert!(ui.get_outfit_ready());
    let get=||super::wardrobe::request(&ui,&person).unwrap();
    assert_eq!(get()["parts"],person["presets"][0]["parts"]);
    super::wardrobe::action(&ui,"outfit-pick","2:0");
    assert_eq!(ui.get_tryon_frames().row_count(),0);
    assert_eq!(get()["parts"]["hair"],"h1");
    assert_eq!(get()["parts"]["headwear"],"c");
    super::wardrobe::action(&ui,"outfit-pick","3:0");
    assert!(get()["parts"].get("headwear").is_none());
    ui.set_wear_mode(true);
    ui.set_has_headwear(true);
    ui.set_has_earring(true);
    ui.set_has_facewear(true);
    ui.set_wear_head(true);
    ui.set_wear_ear(true);
    ui.set_wear_face(true);
    ui.set_wear_note("已自动分出以下配饰，勾选要佩戴的部件。".into());
    ui.set_references(super::strings(vec!["场景人物 1".into()]));
    ui.set_ext_presets(super::strings(vec!["原生预设".into()]));
    ui.set_reference_index(0);
    ui.set_admitted(true);
    super::external::load(&ui,"");
    super::wardrobe::update_wear(&ui);
    if let Some(folder)=std::env::var_os("ACTORS_TEST_FRAMES"){
        ui.set_wear_frames(super::model((0..16).map(|i|{
            super::Image::load_from_path(&PathBuf::from(&folder).join(format!("{i}.png"))).unwrap_or_default()
        }).collect()));
        super::wardrobe::update_wear(&ui);
        assert!(ui.get_wear_dynamic());
    }
    capture(&window,out.as_deref(),"wear",&SIZES,None);
    {
        let prev_inline = ui.get_inline_enabled();
        let prev_orbit = ui.get_orbit_installed();
        ui.set_inline_enabled(true);
        ui.set_orbit_installed(true);
        ui.set_mix_bases(super::strings(vec!["花海咲季".into(), "藤田琴音".into()]));
        ui.set_base_tags(super::strings(vec!["原生".into(), "原生".into()]));
        ui.set_mix_base(0);
        ui.set_source_name("藤田琴音".into());
        ui.set_mix_pick_native(false);
        ui.set_mix_heads(super::strings(vec!["花海咲季 · 初始演出服".into()]));
        ui.set_mix_head(0);
        ui.set_mix_donors(super::strings(vec!["保留原生造型".into(), "桶口圆香 · 服装 2826".into()]));
        ui.set_mix_donor(1);
        ui.set_mix_can_body(true);
        ui.set_mix_replace(true);
        ui.set_mix_faces(super::strings(vec!["原生脸型".into(), "大崎甘奈 · 脸型 01".into()]));
        ui.set_mix_face(0);
        ui.set_mix_hairs(super::strings(vec!["原生发型".into(), "桶口圆香 · 发型 020".into()]));
        ui.set_mix_hair(0);
        capture(&window,out.as_deref(),"wear-inline",&SIZES,None);
        ui.set_mix_pick_native(true);
        capture(&window,out.as_deref(),"wear-tryon-inline",&SIZES,None);
        ui.set_mix_pick_native(false);
        ui.set_inline_enabled(prev_inline);
        ui.set_orbit_installed(prev_orbit);
    }
    assert_eq!(super::wardrobe::wear_mask(&ui),13);
    ui.set_wear_ear(false);
    assert_eq!(super::wardrobe::wear_mask(&ui),9);
    super::wardrobe::update_wear(&ui);
    ui.set_outfit_open(false);
    if ui.get_ext_total()>0{
        let mut history=super::external::CardHistory::default();
        history.action(&ui,"card-delete");
        assert!(ui.get_card_confirm());
        capture(&window,out.as_deref(),"card-delete",&SIZES,None);
        history.action(&ui,"card-cancel");
        assert!(!ui.get_card_confirm());
        if std::env::var_os("ACTORS_TEST_REMOVAL").is_some(){
            let dir=super::external::folder();
            assert!(dir.canonicalize().unwrap().starts_with(std::env::temp_dir().canonicalize().unwrap()));
            let count=ui.get_ext_total();
            history.action(&ui,"card-delete");
            history.action(&ui,"card-confirm");
            assert_eq!(ui.get_ext_total(),count-1);
            assert!(ui.get_card_undo());
            capture(&window,out.as_deref(),"card-removed",&SIZES,None);
            history.action(&ui,"card-undo");
            assert_eq!(ui.get_ext_total(),count);
            assert!(!ui.get_card_undo());
        }
    }
    super::wardrobe::show(&ui,vec![]);
    assert!(!ui.get_outfit_ready());
}

#[test]
#[ignore = "requires the four local model manifests next to the visual test binary"]
fn external_cards() {
    let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(ReviewPlatform(window.clone()))).unwrap();
    crate::music_window::platform::configure_font_fallback();
    let ui=Manager::new().unwrap();
    super::external::load(&ui,"");
    let mut state=State::default();
    state.act(&ui,"external","");
    ui.show().unwrap();
    assert_eq!(ui.get_page(),5);
    let cards=ui.get_external_models();
    assert_eq!(cards.row_count(),ui.get_ext_total().min(8) as usize);
    for j in 0..4 {
        let e=cards.row_data(j).unwrap();
        assert!(e.body_ready && e.body.size().width>0 && e.head.size().width>0);
    }
    let out=std::env::var_os("GAKUACTORS_VISUAL_OUTPUT").map(PathBuf::from);
    capture(&window,out.as_deref(),"external",&SIZES,None);
    if ui.get_ext_total()>8 {
        state.act(&ui,"ext-page","8");
        assert_eq!(ui.get_ext_start(),8);
        state.act(&ui,"ext-page","-8");
    }
    for (i,title) in ["闪耀色彩","百万现场","灰姑娘女孩","赛马娘"].iter().enumerate(){
        ui.set_ext_group(i as i32+1);state.act(&ui,"ext-filter","");
        assert_eq!(ui.get_external_models().row_data(0).unwrap().tags.as_str(),*title);
    }
    state.act(&ui,"ext-mode","pmx");
    capture(&window,out.as_deref(),"external-pmx",&SIZES,None);
    if std::env::var_os("ACTORS_TEST_LIBRARY").is_some(){assert!(ui.get_ext_total()>0);}
    state.act(&ui,"ext-mode","fbx");
    ui.set_ext_query("甜花".into());state.act(&ui,"ext-filter","");
    assert_eq!(ui.get_external_models().row_data(0).unwrap().label.as_str(),"大崎甜花");
}

#[test]
#[ignore = "isolated software window, run separately"]
fn pmx_attachment_switches(){
    let dir=std::env::temp_dir().join(format!("actors-parts-{}",std::process::id()));
    fs::create_dir(&dir).unwrap();
    std::env::set_var("ACTORS_TEST_LIBRARY",&dir);
    for id in ["a","b"]{
        let file=dir.join(format!("{id}.pmx"));
        for ext in ["pmx","stand.pmxpart","wings.pmxpart"]{
            fs::write(file.with_extension(ext),b"").unwrap();
        }
        fs::write(dir.join(format!("{id}.json")),json!({"source":file,"game":"PMX","name":id}).to_string()).unwrap();
    }
    let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(ReviewPlatform(window.clone()))).unwrap();
    let ui=Manager::new().unwrap();
    ui.set_ext_source(2);
    ui.set_pmx_view(true);
    for (button,w,s) in [("",true,false),("toggle-stand",true,true),("toggle-wings",false,true),
                          ("toggle-stand",false,false),("toggle-wings",true,false)]{
        super::external::load(&ui,"a");
        if !button.is_empty(){State::default().act(&ui,button,"a");}
        for _ in 0..2{
            let a=ui.get_external_models().row_data(0).unwrap();
            assert!(a.wings&&a.stand);
            assert_eq!((a.wings_on,a.stand_on),(w,s));
            super::external::load(&ui,"b");
            let b=ui.get_external_models().row_data(0).unwrap();
            assert!(b.wings&&b.stand&&b.wings_on&&!b.stand_on);
            super::external::load(&ui,"a");
        }
    }
    std::env::remove_var("ACTORS_TEST_LIBRARY");
    fs::remove_dir_all(dir).unwrap();
}

#[test]
#[ignore = "read-only installed SCSP library test"]
fn wardrobe_library_scope(){
    let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(ReviewPlatform(window))).unwrap();
    let ui=Manager::new().unwrap();
    ui.set_ext_group(1);
    super::external::load(&ui,"");
    let total=ui.get_ext_total();
    let cards=super::outfit::manifests();
    let people:Vec<Value>=serde_json::from_slice(&fs::read(std::env::var_os("ACTORS_TEST_PEOPLE").unwrap()).unwrap()).unwrap();
    let mut checked=0;
    for start in (0..total).step_by(8){
        ui.set_ext_start(start);
        super::external::load(&ui,"");
        for card in ui.get_external_models().iter(){
            let row=cards.iter().find(|c|c["id"]==card.key.as_str()).unwrap();
            if !row["outfit"]["dress"].is_string(){continue}
            ui.set_mix_data("{}".into());
            super::outfit::init(&ui,people.clone(),cards.clone(),card.key.as_str());
            let req=super::outfit::request(&ui).unwrap();
            assert_eq!(req["parts"],row["outfit"],"{}",card.key);
            assert!(!ui.get_cross_parts());
            for n in 1..ui.get_outfit_presets().row_count(){
                ui.set_outfit_preset(n as i32);
                super::wardrobe::action(&ui,"outfit-preset","");
                assert_eq!(super::outfit::request(&ui).unwrap()["parts"]["dress"],req["parts"]["dress"]);
            }
            ui.set_cross_parts(true);
            super::outfit::change_scope(&ui);
            assert_eq!(super::outfit::request(&ui).unwrap()["cross"],true);
            checked+=1;
        }
    }
    eprintln!("SCSP total {total}, scoped {checked}");
    assert!(checked>0);
}

#[test]
#[ignore = "read-only, requires installed wardrobe, catalog and ACTORS_TEST_PEOPLE"]
fn wardrobe_restore_library() {
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(ReviewPlatform(window.clone()))).unwrap();
    crate::music_window::platform::configure_font_fallback();
    let ui = Manager::new().unwrap();
    ui.set_page(5);
    ui.set_outfit_open(true);
    ui.show().unwrap();
    let read = |path: PathBuf| -> Value { serde_json::from_slice(&fs::read(path).unwrap()).unwrap() };
    let game = super::legacy::music::game_root().unwrap();
    let mut snapshot = read(game.join("GakuLoader/Cache/gakuactors/desktop-catalog.json"))["catalog"].clone();
    if std::env::var_os("ACTORS_TEST_CATALOG_ONLY").is_none() {
        let user = read(game.join("GakuLoader/Configs/gakuactors/actor_presets.json"));
        snapshot["presets"].as_array_mut().unwrap().extend(rows(&user,"presets"));
    }
    let people = read(std::env::var_os("ACTORS_TEST_PEOPLE").unwrap().into());
    let mut cards = super::outfit::manifests();
    let fitted = read(std::env::var_os("ACTORS_TEST_CARDS").unwrap().into());
    for c in &mut cards {
        if let Some(f) = fitted.as_array().unwrap().iter().find(|f| f["id"] == c["id"]) {
            for key in ["canHair", "canFace", "mask"] { c[key] = f[key].clone(); }
        }
    }
    let path = game.join("GakuActors/WardrobeLooks.json");
    let all = read(path.clone());
    let items = all.as_array().unwrap();
    assert!(!items.is_empty());
    ui.set_mix_data(snapshot.to_string().into());
    super::outfit::init_mode(&ui, people.as_array().unwrap().clone(), cards, "", super::outfit::OpenMode::Native);
    assert_eq!(ui.get_mix_saved().row_count(), items.len()+1);
    for (i,item) in items.iter().enumerate().rev().chain(items.iter().enumerate()) {
        let look = &item["look"];
        ui.set_mix_saved_index(i as i32 + 1);
        super::outfit::restore(&ui).unwrap_or_else(|e| panic!("{}: {}",item["name"],e));
        let req = super::outfit::request(&ui).unwrap();
        if look["parts"].is_object() {
            assert_eq!(req["parts"],look["parts"]);
        } else if req["whole"] == true {
            assert_eq!(req["card"],look["card"]);
        } else {
            for key in ["head","body"] { assert_eq!(req["native"][key],look[key]); }
            assert_eq!(req["native"]["headPermille"],look["size"]);
            for key in ["mask","hair_card","face_card"] { assert_eq!(req[key],look[key]); }
            assert_eq!(req["donor"],look["card"]);
            if look["accessory_cards"].is_array() { assert_eq!(req["accessory_cards"],look["accessory_cards"]); }
        }
        eprintln!("restored {} {}", i+1, look["base"]);
    }
    if let Some(dir) = std::env::var_os("GAKUACTORS_VISUAL_OUTPUT") {
        let sizes = [("normal",1280,800,1.), ("small",960,540,1.)];
        capture(&window,Some(Path::new(&dir)),"wardrobe-all",&sizes,None);
        ui.set_saved_actor(1);
        super::outfit::saved(&ui);
        capture(&window,Some(Path::new(&dir)),"wardrobe-filter",&sizes[..1],None);
    }
    assert_eq!(all,read(path));
}

#[test]
#[ignore = "run separately with an isolated software window and temporary library"]
fn wardrobe_preset_roundtrip(){
    let root=std::env::temp_dir().join(format!("actors-preset-{}",std::process::id()));
    fs::create_dir(&root).unwrap();
    let dir=root.join("External");
    fs::create_dir(&dir).unwrap();
    std::env::set_var("ACTORS_TEST_LIBRARY",&dir);
    let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(ReviewPlatform(window))).unwrap();
    let ui=Manager::new().unwrap();
    let parts=json!({"head":"a","hair":"short","dress":"blue"});
    let people=vec![
        json!({"name":"A","actor":"a","presets":[{"id":"blue","parts":parts}],
            "slots":[{"key":"head","choices":[{"id":"a"}]},
                     {"key":"hair","choices":[{"id":"short"}]},
                     {"key":"dress","choices":[{"id":"blue"}]}]}),
        json!({"name":"B","actor":"b","slots":[{"key":"hair","choices":[{"id":"long"}]}]})];
    let cards=vec![json!({"id":"blue","outfit":parts}),json!({"id":"old","name":"A","game":"SCSP","mask":1})];
    super::outfit::init(&ui,people.clone(),cards.clone(),"old");
    assert!(ui.get_mix_full());
    assert_eq!(ui.get_mix_bases().row_count(),2);
    assert_eq!(ui.get_source_name(),"A");
    assert_eq!(super::outfit::request(&ui).unwrap()["card"],"old");
    assert_eq!(ui.get_mix_donors().row_count(),2);
    super::outfit::init(&ui,people.clone(),cards,"blue");
    assert_eq!(super::outfit::spawn(&ui,&json!(-1),"ref").unwrap()["external_id"],"blue");
    ui.set_cross_parts(true);
    super::outfit::change_scope(&ui);
    super::wardrobe::action(&ui,"outfit-pick","1:1");
    let mixed=super::outfit::request(&ui).unwrap();
    assert_eq!(mixed["parts"]["hair"],"long");
    super::outfit::save(&ui).unwrap();
    assert!(super::outfit::save(&ui).is_err());
    ui.set_cross_parts(false);
    super::outfit::change_scope(&ui);
    assert_eq!(super::outfit::request(&ui).unwrap()["parts"],parts);
    ui.set_mix_saved_index(1);
    super::outfit::restore(&ui).unwrap();
    assert_eq!(super::outfit::request(&ui).unwrap(),mixed);
    let snapshot=json!({"presets":[{"id":"p","character":"hski","name":"Saki","head":"h","body":"dress"}]});
    ui.set_mix_data(snapshot.to_string().into());
    let ids=["hat","glasses","ears","face"];
    let cards:Vec<Value>=ids.iter().enumerate().map(|(i,id)|json!({"id":id,"mask":1<<i})).collect();
    let mixed_people=vec![json!({"name":"ExtPerson","actor":"ext","presets":[{"id":"ext1","parts":parts}],
        "slots":[{"key":"head","choices":[{"id":"a"}]},{"key":"hair","choices":[{"id":"short"}]},{"key":"dress","choices":[{"id":"blue"}]}]})];
    let mut mixed_cards=cards.clone();
    mixed_cards.push(json!({"id":"ext1","outfit":parts}));
    super::outfit::init_mode(&ui,mixed_people.clone(),mixed_cards.clone(),"ext1",super::outfit::OpenMode::External);
    assert!(!ui.get_wear_mode());
    assert_eq!(ui.get_mix_bases().row_count(),1);
    assert_eq!(ui.get_mix_bases().row_data(0).unwrap().as_str(),"ExtPerson");
    ui.set_mix_data(snapshot.to_string().into());
    super::outfit::init_mode(&ui,mixed_people,mixed_cards,"",super::outfit::OpenMode::Native);
    assert!(ui.get_wear_mode());
    assert_eq!(ui.get_mix_bases().row_count(),1);
    assert_eq!(ui.get_mix_bases().row_data(0).unwrap().as_str(),"Saki");
    ui.set_mix_data(snapshot.to_string().into());
    super::outfit::init(&ui,people,cards,"");
    for i in 0..4 {super::outfit::pick_accessory(&ui,&format!("{i}:1"));}
    ui.set_mix_size(1120);
    ui.set_save_name("四件混搭".into());
    let cmd=super::outfit::spawn(&ui,&json!(-1),"ref").unwrap();
    assert_eq!(cmd["accessory_cards"],json!(ids));
    assert_eq!(cmd["wear_mask"],15);
    super::outfit::save(&ui).unwrap();
    assert_eq!(ui.get_mix_saved().row_count(),3);
    assert_eq!(ui.get_saved_actors().row_count(),3);
    ui.set_mix_saved_index(1);
    super::outfit::restore(&ui).unwrap();
    assert!(!ui.get_wear_mode());
    assert_eq!(super::outfit::request(&ui).unwrap(),mixed);
    ui.set_saved_actor(2);
    super::outfit::saved(&ui);
    assert_eq!(ui.get_mix_saved().row_count(),2);
    assert_eq!(ui.get_mix_saved().row_data(1).unwrap().as_str(),"四件混搭");
    super::outfit::pick_accessory(&ui,"clear");
    ui.set_mix_size(1000);
    ui.set_mix_saved_index(1);
    super::outfit::restore(&ui).unwrap();
    assert!(ui.get_wear_mode());
    assert_eq!(ui.get_mix_size(),1120);
    assert_eq!(super::outfit::request(&ui).unwrap()["accessory_cards"],json!(ids));
    ui.set_delete_index(1);
    super::outfit::delete(&ui).unwrap();
    assert_eq!(ui.get_saved_actor(),0);
    assert_eq!(ui.get_mix_saved().row_count(),2);
    let saved:Value=serde_json::from_slice(&fs::read(root.join("WardrobeLooks.json")).unwrap()).unwrap();
    assert!(saved.to_string().contains("long"));
    assert!(!saved.to_string().contains("四件混搭"));
    assert_eq!(fs::read_dir(&dir).unwrap().count(),0);
    std::env::remove_var("ACTORS_TEST_LIBRARY");
    fs::remove_file(root.join("WardrobeLooks.json.lock")).unwrap();
    fs::remove_file(root.join("WardrobeLooks.json")).unwrap();
    fs::remove_dir(dir).unwrap();
    fs::remove_dir(root).unwrap();
}

#[test]
#[ignore = "run separately with an installed desktop and SCSP card"]
fn wardrobe_first_open(){
    let (tx,rx)=mpsc::channel::<UiTask>();
    let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    slint::platform::set_platform(Box::new(PreviewWindow(window,tx))).unwrap();
    let ui=Manager::new().unwrap();
    let key=std::env::var("ACTORS_TEST_CARD").unwrap();
    super::external::load(&ui,&key);
    let mut state=State::default();
    for _ in 0..2{
        let start=std::time::Instant::now();
        state.act(&ui,"outfit-open","");
        rx.recv_timeout(std::time::Duration::from_secs(30)).unwrap()();
        let ready=start.elapsed();
        assert!(ui.get_outfit_open() && ui.get_outfit_ready() && ui.get_fitting_parts());
        assert!(!ui.get_cross_parts());
        assert_eq!(super::outfit::spawn(&ui,&json!(-1),"ref").unwrap()["external_id"],key);
        rx.recv_timeout(std::time::Duration::from_secs(60)).unwrap()();
        assert!(!ui.get_fitting_parts());
        eprintln!("selectable={ready:?}, background complete={:?}",start.elapsed());
        ui.set_outfit_open(false);
    }
}
