use crate::legacy::{music,preview};
use serde_json::Value;
use slint::{ComponentHandle,ModelRc,VecModel};
use std::{collections::HashSet,cell::RefCell,rc::Rc,sync::{mpsc,Arc,atomic::{AtomicBool,Ordering}},time::Duration,path::PathBuf};

#[path="music_ui.rs"] mod ui;
#[path="music_platform.rs"] pub(crate) mod platform;
#[path="music_compiled.rs"] mod compiled;
use ui::{CompiledTrackRow,MusicWindow,SongRow,GroupRow};

enum Event {Scan(Result<Vec<Value>,String>), Job(String,Result<(),String>), Mp3Deleted(Result<(),String>), BulkProgress(String), BulkComplete(String), BatchReport(String, Vec<String>), Play(Arc<AtomicBool>,Result<Vec<u8>,String>)}
enum PendingDeletion {
    Compiled(PathBuf, Vec<compiled::Job>),
    Mp3 { source: String, hash: String },
}
#[path="music_art.rs"] mod art;
struct State {art:art::Artwork,pending_play:Option<Arc<AtomicBool>>,songs:Vec<Value>,selected:String,playing_name:String,playing_track:usize,playing_mp3:bool,checked:HashSet<String>,excluded_tracks:HashSet<(String,usize)>,expanded_tracks:Option<String>,pending_delete:Option<PendingDeletion>,multi_mode:bool,busy:bool,player:preview::Player,tx:mpsc::Sender<Event>,alive:Arc<AtomicBool>}
fn field<'a>(v:&'a Value,k:&str)->&'a str {v[k].as_str().unwrap_or("")}
fn flag(v:&Value,k:&str)->bool {v[k].as_bool().unwrap_or(false)}
const SONG_SOURCES: [&str; 4] = ["全部来源", "游戏版", "Live", "BGM"];

fn artist(song: &Value) -> &str {
    match field(song, "performer").trim() {
        "" | "未知" | "未知演唱者" | "未标注演唱者" | "—" => "游戏本体",
        name => name,
    }
}

fn source_index(song: &Value) -> usize {
    match field(song, "kind") {
        "live" => 2,
        "bgm" => 3,
        _ => 1,
    }
}

fn source_title(song: &Value) -> &'static str {
    SONG_SOURCES[source_index(song)]
}

fn artist_groups(song: &Value) -> impl Iterator<Item = &str> {
    std::iter::once(artist(song)).chain(
        song["performer_members"].as_array().into_iter().flatten().filter_map(Value::as_str),
    ).filter(|name| !name.is_empty())
}
fn matches_artist(song: &Value, name: &str) -> bool {
    artist_groups(song).any(|artist| artist == name)
}
fn song_title(v:&Value)->&str {let t=field(v,"title");if t.is_empty(){field(v,"name").trim_end_matches(".awb")}else{t}}
fn variant(v:&Value)->&str {let name=field(v,"name").trim_end_matches(".awb");if name.ends_with("-inst"){"伴奏版"}else if field(v,"kind")=="live"{name.rsplit('_').next().unwrap_or("Live")}else{source_title(v)}}
#[derive(Clone,Copy)] enum BulkAction {Download,Compile,RemoveRaw}
impl BulkAction {
 fn parse(s:&str)->Option<Self>{match s{"bulk-download"=>Some(Self::Download),"bulk-compile"=>Some(Self::Compile),"bulk-raw"=>Some(Self::RemoveRaw),_=>None}}
 fn eligible(self,s:&Value)->bool{match self{Self::Download=>!s["native_cached"].as_bool().unwrap_or_else(||flag(s,"cached")),Self::Compile=>flag(s,"cached")&&!flag(s,"compiled"),Self::RemoveRaw=>flag(s,"own_cached")}}
 fn label(self)->&'static str{match self{Self::Download=>"下载缓存",Self::Compile=>"编译音频",Self::RemoveRaw=>"删除缓存"}}
 fn run(self,name:&str,digest:&str,track:usize)->Result<(),String>{match self{Self::Download=>music::download(name),Self::Compile=>music::prepare_track(name,digest,track),Self::RemoveRaw=>music::remove_raw(digest)}}
}
fn bulk_jobs(songs: &[Value], checked: &HashSet<String>, action: BulkAction) -> Vec<(String,String,usize)> {
    let mut seen = HashSet::new();
    let mut jobs = Vec::new();
    for song in songs.iter().filter(|s| checked.contains(field(s,"name")) && action.eligible(s)) {
        let digest = field(song,"md5");
        let track = match action {
            BulkAction::Compile => music::selected_track(song),
            _ => 0,
        };
        let key = if matches!(action, BulkAction::Download) { field(song,"name") } else { digest };
        if seen.insert((key,track)) {
            jobs.push((field(song,"name").to_owned(),digest.to_owned(),track));
        }
    }
    jobs
}
fn options(songs: &[Value], by_artist: bool) -> Vec<String> {
    let mut values: Vec<String> = if by_artist {
        songs.iter().flat_map(artist_groups).map(str::to_owned).collect()
    } else {
        songs.iter().map(song_title).map(str::to_owned).collect()
    };
    values.sort();
    values.dedup();
    values.insert(0, if by_artist { "全部演唱者" } else { "全部歌曲" }.into());
    values
}
fn artist_folder_rows(
    songs: &[Value], artists: &[String], selected: &str, groups_open: bool, individuals_open: bool,
) -> Vec<GroupRow> {
    let group_names: HashSet<_> = songs.iter()
        .filter(|song| flag(song, "performer_is_group"))
        .map(artist)
        .collect();
    let (groups, individuals): (Vec<_>, Vec<_>) = artists.iter().skip(1)
        .partition(|name| group_names.contains(name.as_str()));
    let mut rows = Vec::new();
    for (key, label, expanded, names) in [
        ("groups", "组合", groups_open, groups),
        ("individuals", "个人", individuals_open, individuals),
    ] {
        rows.push(GroupRow {
            key: key.into(), label: label.into(), count: names.len() as i32,
            folder: true, expanded,
            selected: !expanded && names.iter().any(|name| name.as_str() == selected),
            ..Default::default()
        });
        if expanded {
            rows.extend(names.into_iter().map(|name| GroupRow {
                key: name.as_str().into(), label: name.as_str().into(),
                count: songs.iter().filter(|song| matches_artist(song, name)).count() as i32,
                selected: name == selected, nested: true,
                ..Default::default()
            }));
        }
    }
    rows
}
#[derive(Default)]
struct Filter {
    search: String,
    artist: String,
    title: String,
    kind: i32,
    awb: i32,
    wav: i32,
    mp3: i32,
}

fn matches_resource_status(filter: i32, status: Option<bool>) -> bool {
    match filter {
        1 => status == Some(true),
        2 => status == Some(false),
        3 => status.is_none(),
        _ => true,
    }
}

impl Filter {
    fn matches(&self, song: &Value) -> bool {
        let awb = (field(song,"kind") != "live").then(|| flag(song,"cached"));
        let mp3 = song["player_mp3_name"].is_string().then(|| flag(song,"player_mp3_cached"));
        (self.artist.is_empty() || matches_artist(song,&self.artist))
            && (self.title.is_empty() || song_title(song)==self.title)
            && (self.kind==0 || self.kind as usize==source_index(song))
            && matches_resource_status(self.awb, awb)
            && matches_resource_status(self.wav, Some(has_compiled(song)))
            && matches_resource_status(self.mp3, mp3)
            && (self.search.is_empty() || [field(song,"name"),song_title(song)].into_iter()
                .chain(artist_groups(song)).any(|name| name.to_lowercase().contains(&self.search)))
    }
}

fn has_compiled(song: &Value) -> bool {
    song["compiled_files"].as_array().map_or_else(|| flag(song,"compiled"), |files| !files.is_empty())
}
fn jobs_for_current_song<'a>(songs: &'a [Value], name: &str) -> impl Iterator<Item = music::CompiledFile> + 'a {
    songs.iter().find(|song| field(song,"name") == name).into_iter().flat_map(music::compiled_tracks)
}
fn batch_dialog(ui: &MusicWindow, title: &str, summary: String, rows: Vec<String>, delete: bool) {
    ui.set_batch_dialog_summary(summary.into());
    ui.set_batch_dialog_rows(ModelRc::new(VecModel::from(rows.into_iter().map(Into::into).collect::<Vec<slint::SharedString>>())));
    ui.set_batch_dialog_confirm_label(if delete { "确认删除 WAV".into() } else { "".into() });
    ui.set_batch_dialog_title(title.into());
}
fn confirm(text:&str)->bool {
    use std::iter::once;
    #[link(name="user32")] extern "system" {fn MessageBoxW(hwnd:*mut std::ffi::c_void,text:*const u16,title:*const u16,flags:u32)->i32;}
    let message:Vec<u16>=text.encode_utf16().chain(once(0)).collect();let title:Vec<u16>="乐库".encode_utf16().chain(once(0)).collect();
    unsafe{MessageBoxW(std::ptr::null_mut(),message.as_ptr(),title.as_ptr(),0x24)==6}
}
impl State {
 fn render_bulk(&self,ui:&MusicWindow){
    ui.set_multi_mode(self.multi_mode);ui.set_checked_count(self.checked.len() as i32);
    let selected:Vec<_>=self.songs.iter().filter(|s|self.checked.contains(field(s,"name"))).collect();
    let jobs = compiled::selection(&self.songs, &self.checked, &self.excluded_tracks);
    let unique = compiled::unique(&jobs);
    let total = unique.iter().map(|job| job.file.bytes).sum();
    ui.set_bulk_summary(format!("勾选 {} 个版本 · {} 条音轨\n共 {} 个 WAV · {}", selected.len(), jobs.len(), unique.len(), compiled::bytes(total)).into());
    ui.set_can_bulk_download(selected.iter().any(|s|BulkAction::Download.eligible(s)));ui.set_can_bulk_compile(selected.iter().any(|s|BulkAction::Compile.eligible(s)));ui.set_can_bulk_wave(!jobs.is_empty());ui.set_can_bulk_raw(selected.iter().any(|s|BulkAction::RemoveRaw.eligible(s)));
    let tracks: Vec<_> = jobs_for_current_song(&self.songs, &self.selected)
        .map(|file| CompiledTrackRow {
            number: file.track.to_string().into(),
            label: format!("音轨 {} · {}", file.track, compiled::bytes(file.bytes)).into(),
            checked: !self.excluded_tracks.contains(&(self.selected.clone(), file.track)),
        }).collect();
    ui.set_can_edit_tracks(self.checked.contains(&self.selected) && !tracks.is_empty());
    ui.set_tracks_expanded(self.expanded_tracks.as_ref() == Some(&self.selected));
    ui.set_compiled_tracks(ModelRc::new(VecModel::from(tracks)));
 }
 fn bulk(&mut self,ui:&MusicWindow,action:BulkAction){
    if self.busy||!self.multi_mode{return}let jobs=bulk_jobs(&self.songs,&self.checked,action);
    if jobs.is_empty(){ui.set_notice("所选版本中没有需要执行此操作的资源。".into());return}
    if matches!(action,BulkAction::RemoveRaw) && !confirm(&format!("删除 {} 个旧乐库缓存？游戏主缓存和编译音频将保留。", jobs.len())) { return; }
    self.busy=true;self.render(ui);let tx=self.tx.clone();let alive=self.alive.clone();
    std::thread::spawn(move||{let total=jobs.len();let mut done=0;let mut errors=Vec::new();for (name,digest,track) in jobs{if !alive.load(Ordering::Acquire){break}let _=tx.send(Event::BulkProgress(format!("{}：{}/{}",action.label(),done+errors.len()+1,total)));match action.run(&name,&digest,track){Ok(())=>done+=1,Err(e)=>errors.push(format!("{name}：{e}"))}}let mut result=format!("{}完成：成功 {done} 个资源，失败 {} 个。",action.label(),errors.len());if let Some(e)=errors.first(){result.push_str(&format!(" {e}"));}let _=tx.send(Event::BulkComplete(result));});
 }
 fn batch_compiled(&mut self, ui: &MusicWindow, delete: bool) {
    if self.busy || !self.multi_mode { return; }
    music::refresh_many(&mut self.songs);
    let jobs = compiled::selection(&self.songs, &self.checked, &self.excluded_tracks);
    self.render(ui);
    if jobs.is_empty() {
        ui.set_notice("还没有选择已编译的音轨。".into());
        return;
    }
    let game = match music::game_root() {
        Ok(root) => root,
        Err(error) => { ui.set_notice(error.into()); return; }
    };
    if delete {
        let jobs: Vec<_> = compiled::unique(&jobs).into_iter().cloned().collect();
        let total = jobs.iter().map(|job| job.file.bytes).sum();
        let mut rows = Vec::new();
        for job in &jobs {
            let filename = job.source(&game).file_name().unwrap_or_default().to_string_lossy().into_owned();
            rows.push(format!("{} · {}", filename, compiled::bytes(job.file.bytes)));
            for song in self.songs.iter().filter(|song| field(song,"md5") == job.digest) {
                rows.push(format!("　影响 {} · 音轨 {}\n　{}", compiled::version_label(song), job.file.track, field(song,"name")));
            }
        }
        let summary = format!("将删除 {} 个 WAV，预计释放 {}。游戏主缓存保留。", jobs.len(), compiled::bytes(total));
        self.pending_delete = Some(PendingDeletion::Compiled(game, jobs));
        batch_dialog(ui, "确认清理已编译音频", summary, rows, true);
    } else {
        let target = match platform::choose_export_folder(ui.window()) {
            Ok(Some(path)) => path,
            Ok(None) => return,
            Err(error) => { ui.set_notice(error.into()); return; }
        };
        let protected = [game.join("octo"), music::compiled_directory(&game)];
        let Ok(target) = target.canonicalize() else { ui.set_notice("无法访问导出文件夹。".into()); return; };
        if protected.iter().filter_map(|root| root.canonicalize().ok()).any(|root| target.starts_with(root)) {
            ui.set_notice("请选择游戏缓存和编译缓存之外的文件夹。".into());
            return;
        }
        self.run_compiled_batch(ui, game, jobs, Some(target));
    }
 }

 fn run_compiled_batch(&mut self, ui: &MusicWindow, game: PathBuf, jobs: Vec<compiled::Job>, target: Option<PathBuf>) {
    self.busy = true;
    self.render(ui);
    let tx = self.tx.clone();
    let alive = self.alive.clone();
    std::thread::spawn(move || {
        let verb = if target.is_some() { "导出" } else { "清理" };
        let names = compiled::export_names(&jobs);
        let (mut done, mut skipped, mut failed) = (0, 0, 0);
        let mut rows = Vec::new();
        for (index, (job, name)) in jobs.iter().zip(names).enumerate() {
            if !alive.load(Ordering::Acquire) { break; }
            let _ = tx.send(Event::BulkProgress(format!("{verb} {}/{}", index + 1, jobs.len())));
            let result = match &target {
                Some(folder) => job.export(&game, &folder.join(&name)),
                None => job.delete(&game).map(|()| true),
            };
            match result {
                Ok(true) => done += 1,
                Ok(false) => { skipped += 1; rows.push(format!("已跳过同名文件 · {name}")); }
                Err(error) => { failed += 1; rows.push(format!("{name} · {error}")); }
            }
        }
        let summary = format!("{verb}结束 · 成功 {done}，跳过 {skipped}，失败 {failed}");
        let _ = tx.send(Event::BatchReport(summary, rows));
    });
 }
 fn sync_selection(&mut self,ui:&MusicWindow){let visible=self.visible(ui);if !visible.contains(&self.selected){self.selected=visible.first().cloned().unwrap_or_default();}}
 fn filter(&self,ui:&MusicWindow)->Filter {let artists=options(&self.songs,true);let titles=options(&self.songs,false);Filter{search:ui.get_search().trim().to_lowercase(),artist:if ui.get_artist_index()>0{artists.get(ui.get_artist_index() as usize).cloned().unwrap_or_default()}else{String::new()},title:if ui.get_title_index()>0{titles.get(ui.get_title_index() as usize).cloned().unwrap_or_default()}else{String::new()},kind:ui.get_kind_index(),awb:ui.get_awb_filter(),wav:ui.get_wav_filter(),mp3:ui.get_mp3_filter()}}
 fn visible(&self,ui:&MusicWindow)->Vec<String>{let f=self.filter(ui);self.songs.iter().filter(|s|f.matches(s)).map(|s|field(s,"name").to_owned()).collect()}
 fn render_background(&self,ui:&MusicWindow){
    let (index,count)=self.art.position(&self.selected);
    ui.set_background_step(if count>1{format!("{index}/{count}").into()}else{"".into()});
    ui.set_backdrop(self.art.preview(&self.selected,true));
 }
 fn render(&self,ui:&MusicWindow){
    let filter=self.filter(ui);let artists=options(&self.songs,true);let titles=options(&self.songs,false);
    ui.set_artist_options(ModelRc::new(VecModel::from(artists.iter().map(|v|v.as_str().into()).collect::<Vec<slint::SharedString>>())));ui.set_title_options(ModelRc::new(VecModel::from(titles.iter().map(|v|v.as_str().into()).collect::<Vec<slint::SharedString>>())));
    let groups = match ui.get_group_mode() {
        0 => artist_folder_rows(&self.songs, &artists, &filter.artist,
            ui.get_groups_expanded(), ui.get_individuals_expanded()),
        1 => titles.iter().skip(1).map(|name| GroupRow {
            key: name.as_str().into(), label: name.as_str().into(),
            count: self.songs.iter().filter(|song| song_title(song) == name).count() as i32,
            selected: filter.title == *name,
            ..Default::default()
        }).collect(),
        2 => SONG_SOURCES.iter().enumerate().skip(1).map(|(index, &name)| GroupRow {
            key: index.to_string().into(), label: name.into(),
            count: self.songs.iter().filter(|song| source_index(song) == index).count() as i32,
            selected: filter.kind as usize == index,
            ..Default::default()
        }).collect(),
        _ => Vec::new(),
    };
    ui.set_groups(ModelRc::new(VecModel::from(groups)));
    let mut visible: Vec<_> = self.songs.iter().filter(|song| filter.matches(song)).collect();
    if filter.wav == 1 {
        match ui.get_compiled_sort() {
            1 => visible.sort_by_cached_key(|song| std::cmp::Reverse(music::compiled_tracks(song).map(|file| file.bytes).sum::<u64>())),
            2 => visible.sort_by_cached_key(|song| std::cmp::Reverse(music::compiled_tracks(song).map(|file| file.modified).max())),
            _ => {}
        }
    }
    let list:Vec<SongRow>=visible.into_iter().map(|s|{
        let name=field(s,"name");
        let files = music::compiled_tracks(s).count();
        let status = if files > 1 { format!("{files} 轨") } else if has_compiled(s) { "已编译".into() } else { "未编译".into() };
        let cache = match (field(s,"kind") == "live", flag(s,"cached")) {
            (true, true) => "Live 已缓存",
            (true, false) => "Live 未缓存",
            (false, true) => "已缓存",
            (false, false) => "未缓存",
        };
        let mp3_cache = if flag(s,"player_mp3_cached") { "已缓存" }
            else if s["player_mp3_name"].is_string() { "未缓存" }
            else { "—" };
        SongRow{cover:self.art.preview(name,false),name:name.into(),title:song_title(s).into(),subtitle:artist(s).into(),variant:variant(s).into(),checked:self.checked.contains(name),cached:cache.into(),compiled:status.into(),mp3_cache:mp3_cache.into(),selected:name==self.selected}
    }).collect();
    ui.set_result_label(format!("{} 个版本",list.len()).into());ui.set_visible_count(list.len() as i32);ui.set_visible_checked(list.iter().filter(|r|r.checked).count() as i32);ui.set_scope_title(if !filter.artist.is_empty(){filter.artist.clone().into()}else if !filter.title.is_empty(){filter.title.clone().into()}else if filter.kind>0{SONG_SOURCES[filter.kind as usize].into()}else{match ui.get_group_mode(){0=>"演唱者",1=>"歌曲名",2=>"歌曲来源",_=>"全部歌曲"}.into()});ui.set_songs(ModelRc::new(VecModel::from(list)));ui.set_busy(self.busy);
    ui.set_playing_key(self.playing_name.clone().into());
    if let Some(song) = self.songs.iter().find(|s| field(s,"name") == self.playing_name) {
        let title = song_title(song);
        ui.set_now_title(if music::track_count(song) > 1 {
            format!("{title} · 音轨 {}", self.playing_track.max(1)).into()
        } else { title.into() });
        ui.set_now_artist(format!("{} · {}", artist(song), if self.player.paused {
            "已暂停"
        } else if self.pending_play.is_some() { "正在准备" } else if self.player.open { "正在播放" } else { "已停止" }).into());
    }
    self.render_bulk(ui);
    let song=self.songs.iter().find(|s|field(s,"name")==self.selected);
    let track = song.map(music::selected_track).unwrap_or(0);
    let count = song.map(music::track_count).unwrap_or(0);
    let options: Vec<slint::SharedString> = (1..=count).map(|number| format!("音轨 {number}").into()).collect();
    ui.set_track_options(ModelRc::new(VecModel::from(options)));
    ui.set_track_index(track.saturating_sub(1) as i32);
    ui.set_cover(self.art.preview(&self.selected,false));
    self.render_background(ui);
    ui.set_has_song(song.is_some());
    if let Some(s)=song {
        ui.set_detail_title(song_title(s).into());
        ui.set_detail_subtitle(format!("{}  ·  {}",artist(s),variant(s)).into());
        ui.set_resource(field(s,"name").into());
        if ui.get_source_song().as_str() != self.selected {
            ui.set_source_song(self.selected.clone().into());
            ui.set_source_index(0);
        }
        ui.set_has_player_mp3(s["player_mp3_name"].is_string());
        ui.set_source_kind(if field(s,"kind") == "live" { "Live".into() } else { "AWB".into() });
        let cached=flag(s,"cached");let own=flag(s,"own_cached");let compiled=flag(s,"compiled");let native=flag(s,"native_cached");let mp3=flag(s,"player_mp3_cached");ui.set_cached(cached);ui.set_player_mp3_cached(mp3);ui.set_native_cached(native);ui.set_own_cached(own);ui.set_compiled(compiled);
        ui.set_cache_label(if native{"已缓存 · 游戏管理".into()}else if flag(s,"game_cached"){"原始音频已有 · 待游戏确认".into()}else if own{"已缓存 · 旧乐库".into()}else if cached{"已缓存".into()}else{"未缓存".into()});
        ui.set_compile_label(if compiled{"已编译 · WAV".into()}else{"未编译".into()});
    } else {ui.set_has_player_mp3(false);ui.set_cached(false);ui.set_player_mp3_cached(false);ui.set_native_cached(false);ui.set_own_cached(false);ui.set_compiled(false);ui.set_detail_title("选择一首歌曲".into());ui.set_detail_subtitle("".into());ui.set_resource("".into());ui.set_cache_label("未缓存".into());ui.set_compile_label("未编译".into());}
    ui.set_preparing(self.pending_play.is_some());
    ui.set_playing(self.player.open);ui.set_paused(self.player.paused);ui.set_selected_current((self.player.open || self.pending_play.is_some()) && self.playing_name==self.selected && (self.playing_mp3 || self.playing_track.max(1)==track.max(1)) && self.playing_mp3==(ui.get_has_player_mp3() && ui.get_source_index()==0));
 }
 fn cancel_play(&mut self) {
    if let Some(token) = self.pending_play.take() { token.store(true, Ordering::Release); }
    let _ = self.player.stop();
 }
 fn scan(&mut self,ui:&MusicWindow){if self.busy{return}self.busy=true;ui.set_notice("正在读取游戏歌曲清单…".into());self.render(ui);let tx=self.tx.clone();std::thread::spawn(move||{let _=tx.send(Event::Scan(music::scan()));});}
 fn action(&mut self,ui:&MusicWindow,action:&str,arg:&str){
    if action == "batch-dialog-close" {
        self.pending_delete = None;
        ui.set_batch_dialog_title("".into());
        return;
    }
    if action == "batch-delete-confirm" {
        let Some(deletion) = self.pending_delete.take() else { return; };
        ui.set_batch_dialog_title("".into());
        match deletion {
            PendingDeletion::Compiled(game, jobs) => self.run_compiled_batch(ui, game, jobs, None),
            PendingDeletion::Mp3 { source, hash } => {
                self.busy = true;
                ui.set_notice("正在删除 MP3 缓存…".into());
                self.render(ui);
                let tx = self.tx.clone();
                std::thread::spawn(move || {
                    let result = music::delete_mp3(&source, &hash);
                    let _ = tx.send(Event::Mp3Deleted(result));
                });
            }
        }
        return;
    }
    if !ui.get_batch_dialog_title().is_empty() { return; }
    match action {
        "bulk-wave" | "bulk-export" => { self.batch_compiled(ui, action == "bulk-wave"); return; }
        "compiled-filter" => {
            ui.set_wav_filter(if ui.get_wav_filter() == 1 { 0 } else { 1 });
            self.sync_selection(ui);
            self.render(ui);
            return;
        }
        "compiled-sort" => { self.render(ui); return; }
        "compiled-expand" if !self.busy && self.checked.contains(&self.selected) => {
            self.expanded_tracks = (self.expanded_tracks.as_ref() != Some(&self.selected)).then(|| self.selected.clone());
            self.render(ui);
            return;
        }
        "compiled-track" if !self.busy && self.checked.contains(&self.selected) => {
            if let Ok(track) = arg.parse::<usize>() {
                if jobs_for_current_song(&self.songs, &self.selected).any(|file| file.track == track) {
                    let key = (self.selected.clone(), track);
                    if !self.excluded_tracks.remove(&key) { self.excluded_tracks.insert(key); }
                    self.render(ui);
                }
            }
            return;
        }
        _ => {}
    }
    if action == "open-compiled-folder" {
        let result = music::game_root().and_then(|root| {
            let directory = music::compiled_folder_for_shell(&root)?;
            std::fs::create_dir_all(&directory).map_err(|error| format!("无法创建编译音频文件夹：{error}"))?;
            platform::open_folder(&directory)
        });
        if let Err(error) = result { ui.set_notice(error.into()); }
        return;
    }
    if let Some(op)=BulkAction::parse(action){self.bulk(ui,op);return}
    if action=="multi-toggle" || action=="clear-checks" {
        if !self.busy {
            if action=="multi-toggle" { self.multi_mode=!self.multi_mode; }
            self.checked.clear();
            self.excluded_tracks.clear();
            self.expanded_tracks = None;
            self.render(ui);
        }
        return;
    }
    if action=="check"{
        if self.multi_mode&&!self.busy&&self.songs.iter().any(|s|field(s,"name")==arg){
            if self.checked.remove(arg) { self.excluded_tracks.retain(|(name,_)| name!=arg); }
            else { self.checked.insert(arg.into()); self.selected=arg.into(); }
            self.render(ui);
        }
        return;
    }
    if action=="check-visible"{
        if self.multi_mode&&!self.busy{
            for name in self.visible(ui){if arg=="1"{self.checked.insert(name);}else{self.checked.remove(&name);}}
            self.excluded_tracks.retain(|(name,_)| self.checked.contains(name));
            self.render(ui);
        }
        return;
    }
    if action=="clear-filter"{ui.set_title_index(0);ui.set_kind_index(0);ui.set_awb_filter(0);ui.set_wav_filter(0);ui.set_mp3_filter(0);self.sync_selection(ui);self.render(ui);return}
    if action=="filter"{self.sync_selection(ui);self.render(ui);return}
    if action=="reset"{ui.set_group_mode(3);ui.set_search("".into());ui.set_artist_index(0);ui.set_title_index(0);ui.set_kind_index(0);ui.set_awb_filter(0);ui.set_wav_filter(0);ui.set_mp3_filter(0);self.sync_selection(ui);self.render(ui);return}
    if action == "group-mode" {
        let Ok(mode) = arg.parse::<i32>() else { return };
        if (0..=2).contains(&mode) && mode != ui.get_group_mode() {
            ui.set_group_mode(mode);
            ui.set_artist_index(0);
            ui.set_title_index(0);
            ui.set_kind_index(0);
            self.sync_selection(ui);
            self.render(ui);
        }
        return;
    }
    if action == "artist-folder" && ui.get_group_mode() == 0 {
        match arg {
            "groups" => ui.set_groups_expanded(!ui.get_groups_expanded()),
            "individuals" => ui.set_individuals_expanded(!ui.get_individuals_expanded()),
            _ => return,
        }
        self.render(ui);
        return;
    }
    if action=="group"{
        match ui.get_group_mode() {
            0 | 1 => {
                let by_artist = ui.get_group_mode() == 0;
                let index = options(&self.songs,by_artist).iter().position(|value| value==arg).unwrap_or(0) as i32;
                if by_artist { ui.set_artist_index(index); ui.set_title_index(0); }
                else { ui.set_title_index(index); ui.set_artist_index(0); }
            }
            2 => {
                ui.set_kind_index(arg.parse::<i32>().ok().filter(|index| (1..=3).contains(index)).unwrap_or(0));
                ui.set_artist_index(0);
                ui.set_title_index(0);
            }
            _ => return,
        }
        self.sync_selection(ui);self.render(ui);return
    }
    if action=="source"{self.render(ui);return}
    if matches!(action,"next-background"|"previous-background"){
        self.art.step(&self.selected,action=="next-background");
        self.render_background(ui);
        return
    }
    if matches!(action,"save-cover"|"save-background"){
        match self.art.save(&self.selected,action=="save-background"){
            Ok(Some(path))=>ui.set_notice(format!("已保存至 {}",path.display()).into()),
            Err(e)=>ui.set_notice(e.into()),Ok(None)=>{}
        }
        return
    }
    if action=="select"{self.selected=arg.into();self.render(ui);return}if action=="scan"{self.scan(ui);return}
    if action=="pause"{if let Err(e)=self.player.toggle_pause(){ui.set_notice(e.into());}self.render(ui);return}
    if action=="stop"{self.cancel_play();ui.set_notice("播放已停止。".into());self.render(ui);return}
    if self.busy{return}
    if action == "track" {
        if let Some(song) = self.songs.iter_mut().find(|s|field(s,"name")==self.selected) {
            let track = (ui.get_track_index().max(0) as usize) + 1;
            if track <= music::track_count(song) {
                song["track"] = track.into();
                music::refresh(song);
            }
        }
        self.sync_selection(ui);
        self.render(ui);
        return;
    }
    let Some(song)=self.songs.iter().find(|s|field(s,"name")==self.selected) else{return};
    let name=self.selected.clone();let digest=field(song,"md5").to_owned();
    let track = music::selected_track(song);
    let mp3 = song["player_mp3_name"].as_str()
        .map(|name| (name.to_owned(), field(song,"player_mp3_md5").to_owned()));
    if matches!(action, "download-mp3" | "delete-mp3") {
        let Some((source, hash)) = mp3 else { return; };
        let delete = action == "delete-mp3";
        if self.busy || delete != flag(song, "player_mp3_cached") { return; }
        if delete {
            let title = song_title(song);
            let performer = artist(song);
            self.pending_delete = Some(PendingDeletion::Mp3 { source, hash });
            batch_dialog(ui, "删除 MP3 缓存", format!("删除「{title}」· {performer} 的游戏 MP3 缓存？请先启动游戏并进入主页。"), Vec::new(), false);
            ui.set_batch_dialog_confirm_label("确认删除 MP3".into());
            return;
        }
        self.busy = true;
        ui.set_notice("正在下载 MP3…".into());
        self.render(ui);
        let tx = self.tx.clone();
        std::thread::spawn(move || {
            let result = music::download(&source);
            let _ = tx.send(Event::Job("MP3 已缓存".into(), result));
        });
        return;
    }
    let mp3 = mp3.filter(|_| ui.get_source_index() == 0);
    let play_mp3 = mp3.is_some();
    match action {
      "delete-cache"|"delete-compiled"=>{let own=flag(song,"own_cached");let compiled=flag(song,"compiled");if (action=="delete-cache"&&!own)||(action=="delete-compiled"&&!compiled){return}let msg=if action=="delete-cache"{"删除乐库下载的原始资源？已编译的音频会保留。"}else{"删除已编译音频？原始缓存会保留。"};if !confirm(msg){return}let result=if action=="delete-cache"{music::remove_raw(&digest)}else{music::remove_track_preview(&digest,track)};ui.set_notice(match result{Ok(())=>"删除完成。".into(),Err(e)=>e.into()});music::refresh_many(&mut self.songs);self.render(ui);},
      "download"|"compile"=>{if action=="compile"&&!flag(song,"cached"){ui.set_notice("请先下载缓存。".into());return}self.busy=true;ui.set_notice(if action=="download"{"正在下载缓存…".into()}else{"正在编译音频…".into()});self.render(ui);let tx=self.tx.clone();let act=action.to_owned();std::thread::spawn(move||{let r=if act=="download"{music::download(&name)}else{music::prepare_track(&name,&digest,track)};let _=tx.send(Event::Job(name,r));});},
      "export"=>{let export_name = if music::track_count(song)>1 {format!("{}-track-{track}",name.trim_end_matches(".awb"))}else{name.clone()};let Some(path)=(unsafe{crate::legacy::choose_audio_path(std::ptr::null_mut(),&export_name)})else{return};if path.exists(){ui.set_notice("目标文件已存在，请选择其他文件名。".into());return}self.busy=true;ui.set_notice("正在准备导出…".into());self.render(ui);let tx=self.tx.clone();std::thread::spawn(move||{let r=music::prepare_track_preview(&name,&digest,track,&path);let _=tx.send(Event::Job(name,r));});},
      "play" => {
        if ui.get_selected_current() {
            if self.player.paused {
                if let Err(e) = self.player.toggle_pause() { ui.set_notice(e.into()); }
                self.render(ui);
            }
            return;
        }
        let song = song.clone();
        self.cancel_play();
        let token = Arc::new(AtomicBool::new(false));
        self.pending_play = Some(token.clone());
        self.playing_name = name;
        self.playing_track = track;
        self.playing_mp3 = play_mp3;
        ui.set_notice(if flag(&song, if play_mp3 { "player_mp3_cached" } else { "cached" }) || (!play_mp3 && flag(&song,"compiled")) {
            "正在准备内存播放…".into()
        } else { "正在下载缺失的原始音源…".into() });
        self.render(ui);
        let tx = self.tx.clone();
        std::thread::spawn(move || {
            let result = music::playback_bytes(&song, play_mp3, &token);
            if !token.load(Ordering::Acquire) {
                let _ = tx.send(Event::Play(token, result));
            }
        });
      },
      _=>{}
    }
 }
}

pub fn run()->Result<(),slint::PlatformError>{
 platform::configure_font_fallback();
 let ui=MusicWindow::new()?;let (tx,rx)=mpsc::channel();let state=Rc::new(RefCell::new(State{art:Default::default(),pending_play:None,songs:Vec::new(),selected:String::new(),playing_name:String::new(),playing_track:0,playing_mp3:false,checked:HashSet::new(),excluded_tracks:HashSet::new(),expanded_tracks:None,pending_delete:None,multi_mode:false,busy:false,player:preview::Player::new(),tx,alive:Arc::new(AtomicBool::new(true))}));
 ui.set_volume(state.borrow().player.volume as f32);state.borrow_mut().scan(&ui);
 let weak=ui.as_weak();let st=state.clone();ui.on_action(move|a,b|{if let Some(ui)=weak.upgrade(){st.borrow_mut().action(&ui,&a,&b);}});
 let weak=ui.as_weak();let st=state.clone();ui.on_search_changed(move||{if let Some(ui)=weak.upgrade(){let mut st=st.borrow_mut();st.sync_selection(&ui);st.render(&ui);}});
 let weak=ui.as_weak();let st=state.clone();ui.on_seek(move|value|{if let Some(ui)=weak.upgrade(){let mut st=st.borrow_mut();let at=(value.clamp(0.0,1000.0)*st.player.length as f32/1000.0) as u32;if let Err(e)=st.player.seek(at){ui.set_notice(e.into());}}});
 let weak=ui.as_weak();let st=state.clone();ui.on_volume_changed(move|value|{if let Some(ui)=weak.upgrade(){let mut st=st.borrow_mut();let value=value.round().clamp(0.0,100.0) as u32;if let Err(e)=st.player.set_volume(value){ui.set_notice(e.into());}}});
 let weak=ui.as_weak();let st=state.clone();ui.on_volume_save(move||{if let Some(ui)=weak.upgrade(){if let Err(e)=preview::save_volume(st.borrow().player.volume){ui.set_notice(e.into());}}});
 let mut pictures=art::load();
 let timer=slint::Timer::default();let weak=ui.as_weak();let st=state.clone();let mut title_bar_ready=false;
 let mut shown_seconds = (0, 0);
 timer.start(slint::TimerMode::Repeated,Duration::from_millis(33),move||{
    let Some(ui)=weak.upgrade()else{return};
    if !title_bar_ready{title_bar_ready=platform::sync_title_bar(ui.window(),2);}
    let mut st=st.borrow_mut();
    let selected=st.selected.clone();
    let mut changed=st.art.update(&mut pictures,&selected);
    for event in rx.try_iter(){
    if let Event::BulkProgress(message)=event{ui.set_notice(message.into());continue}
    if let Event::Play(token, result) = event {
        if !st.pending_play.as_ref().is_some_and(|active| Arc::ptr_eq(active, &token)) { continue; }
        st.pending_play = None;
        let mp3 = st.playing_mp3;
        let name = st.playing_name.clone();
        if let Some(song) = st.songs.iter_mut().find(|s| field(s,"name") == name) {
            if !flag(song, if mp3 { "player_mp3_cached" } else { "cached" }) {
                music::refresh_many(std::slice::from_mut(song));
            }
        }
        ui.set_notice(match result.and_then(|audio| st.player.play_memory(audio, mp3)) {
            Ok(()) => format!("正在内存播放 {} · {name}", if mp3 { "MP3" } else { "WAV" }).into(),
            Err(e) => e.into(),
        });
        changed = true;
        continue;
    }
    st.busy=false;changed=true;match event{
    Event::Scan(Ok(songs))=>{
        let updated = songs.iter().filter(|song| flag(song, "compiled_updated")).count();
        let mut notice = format!("检索完成：{} 个版本。", songs.len());
        if updated > 0 { notice.push_str(&format!("已重编 {updated} 个版本的音频。")); }
        if let Some(song) = songs.iter().find(|song| song["cache_update_error"].is_string()) {
            notice.push_str(&format!("{} 更新未完成：{}", field(song, "title"), field(song, "cache_update_error")));
        }
        ui.set_notice(notice.into());
        st.songs=songs;let names:HashSet<String>=st.songs.iter().map(|s|field(s,"name").to_owned()).collect();st.checked.retain(|n|names.contains(n));st.excluded_tracks.retain(|(name,_)|names.contains(name));st.sync_selection(&ui);
    },Event::Scan(Err(e))=>ui.set_notice(e.into()),
    Event::Mp3Deleted(Ok(()))=>ui.set_notice("已删除 MP3 缓存。".into()),
    Event::Mp3Deleted(Err(error))=>{
        ui.set_notice(error.clone().into());
        batch_dialog(&ui, "无法删除 MP3", error, Vec::new(), false);
    },
    Event::Job(name,r)=>ui.set_notice(match r{Ok(())=>format!("操作完成：{name}").into(),Err(e)=>e.into()}),
    Event::BulkComplete(message)=>ui.set_notice(message.into()),Event::BulkProgress(_)=>{},
    Event::BatchReport(summary, rows)=>{
        ui.set_notice(summary.clone().into());
        if !rows.is_empty() { batch_dialog(&ui, "批量操作结果", summary, rows, false); }
    },
    Event::Play(..) => unreachable!(),
 }music::refresh_many(&mut st.songs);st.sync_selection(&ui);}
 if st.player.finished() {
    let _ = st.player.stop();
    ui.set_notice("本曲播放完毕。".into());
    changed = true;
 }
 if changed { st.render(&ui); }
 if !st.player.open && ui.get_seek_value() == 0.0 && shown_seconds == (0, 0) { return; }
 let pos = st.player.position().unwrap_or(0);
 let len = st.player.length;
 let time = |v:u32| format!("{:02}:{:02}", v/60000, (v/1000)%60);
 if shown_seconds.0 != pos/1000 { ui.set_current_time(time(pos).into()); }
 if shown_seconds.1 != len/1000 { ui.set_total_time(time(len).into()); }
 shown_seconds = (pos/1000, len/1000);
 if !ui.get_seeking() { ui.set_seek_value(if len>0 { pos as f32*1000.0/len as f32 } else { 0.0 }); }
 });
 ui.show()?;platform::sync_title_bar(ui.window(),2);
 // Observe without consuming events: a click outside search must also perform
 // its original action, including on otherwise non-focusable list rows.
 {
   use slint::winit_030::{WinitWindowAccessor,EventResult,winit::event::{WindowEvent,ElementState,TouchPhase}};
   let weak=ui.as_weak();let mut cursor=None;
   ui.window().on_winit_window_event(move|window,event|{
     let point=match event {
       WindowEvent::CursorMoved{position,..}=>{cursor=Some(*position);None},
       WindowEvent::MouseInput{state:ElementState::Pressed,..}=>cursor,
       WindowEvent::Touch(touch) if touch.phase==TouchPhase::Started=>Some(touch.location),
       WindowEvent::Focused(false)=>{if let Some(ui)=weak.upgrade(){ui.invoke_dismiss_search();}None},
       _=>None,
     };
     if let (Some(point),Some(ui))=(point,weak.upgrade()){let p=point.to_logical::<f32>(window.scale_factor() as f64);ui.invoke_pointer_down(p.x,p.y);}
     EventResult::Propagate
   });
 }
 let result=ui.run();state.borrow_mut().cancel_play();state.borrow().alive.store(false,Ordering::Release);result
}

#[cfg(test)]
pub(crate) fn visual_fixture() -> MusicWindow {
    let ui = MusicWindow::new().unwrap();
    ui.set_scope_title("全部歌曲".into());
    ui.set_result_label("3 个版本".into());
    ui.set_groups(Rc::new(VecModel::from(vec![
        GroupRow { key: "all".into(), label: "全部歌曲".into(), count: 3, selected: true, ..Default::default() },
        GroupRow { key: "fktn".into(), label: "藤田琴音".into(), count: 2, selected: false, ..Default::default() },
    ])).into());
    ui.set_songs(Rc::new(VecModel::from(vec![
        SongRow { name: "demo-a".into(), title: "初".into(), subtitle: "藤田琴音".into(), variant: "Live".into(),
            cached: "已缓存".into(), compiled:"已编译".into(), mp3_cache:"—".into(), selected: true, ..Default::default() },
        SongRow { name: "demo-b".into(), title: "光景".into(), subtitle: "篠澤広".into(), ..Default::default() },
        SongRow { name: "demo-c".into(), title: "世界一可愛い私".into(), subtitle: "藤田琴音".into(), ..Default::default() },
    ])).into());
    ui.set_detail_title("初".into());
    ui.set_detail_subtitle("藤田琴音 · Live".into());
    ui.set_has_song(true);
    ui.set_cached(true);
    ui.set_native_cached(true);
    ui.set_compiled(true);
    ui.set_cache_label("已缓存 · 游戏管理".into());
    ui.set_compile_label("已编译 · WAV".into());
    ui.set_playing_key("demo-a".into());
    ui.set_playing(true);
    ui.set_selected_current(true);
    ui.set_source_kind("Live".into());
    ui.set_now_title("初".into());
    ui.set_now_artist("藤田琴音".into());
    ui
}

#[cfg(test)] mod layout_tests {
 use super::*;
 use slint::platform::{Platform,PlatformError,WindowAdapter,software_renderer::{MinimalSoftwareWindow,RepaintBufferType}};
 use slint::{PhysicalSize,Rgb8Pixel,Model};
 struct TestPlatform {window:Rc<MinimalSoftwareWindow>}
 slint::slint! {
   #[edition="1.19"]
   export component FontFallbackProbe inherits Window {
     in property <string> family:"Microsoft YaHei UI";
     default-font-family:root.family; background:#101219;
     in property <string> sample:"∀";
     Text {text:root.sample;font-size:32px;color:#eff1f7;}
   }
 }
 impl Platform for TestPlatform {fn create_window_adapter(&self)->Result<Rc<dyn WindowAdapter>,PlatformError>{Ok(self.window.clone())}}
 #[test]
 fn playback_bars_move_between_old_steps_and_freeze_on_pause() {
    struct Clock(Rc<MinimalSoftwareWindow>, Rc<std::cell::Cell<u64>>);
    impl Platform for Clock {
        fn create_window_adapter(&self)->Result<Rc<dyn WindowAdapter>,PlatformError>{ Ok(self.0.clone()) }
        fn duration_since_start(&self) -> Duration { Duration::from_millis(self.1.get()) }
    }
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    let ms = Rc::new(std::cell::Cell::new(0u64));
    slint::platform::set_platform(Box::new(Clock(window.clone(), ms.clone()))).unwrap();
    let ui = visual_fixture();
    ui.show().unwrap();
    window.set_size(PhysicalSize::new(1280,800));
    let mut pixels = vec![Rgb8Pixel::default();1280*800];
    let mut frame = |tick| {
        ms.set(tick);
        slint::platform::update_timers_and_animations();
        window.request_redraw();
        window.draw_if_needed(|renderer| { renderer.render(&mut pixels,1280); });
        (155..210).flat_map(|y| pixels[y*1280+218..y*1280+250].iter().map(|p| p.r)).collect::<Vec<_>>()
    };
    let frames: HashSet<_> = (0..10).map(|i| frame(i*17)).collect();
    println!("distinct bar frames in 153ms: {}",frames.len());
    assert!(frames.len() >= 6);
    ui.set_paused(true);
    assert_eq!(frame(200), frame(350));
 }
 fn fixture()->Vec<Value>{vec![serde_json::json!({"name":"track-a","title":"初","performer":"冰渡香名江","kind":"general","cached":true,"compiled":true,"own_cached":true}),serde_json::json!({"name":"track-b","title":"初","performer":"冰渡香名江","kind":"live","cached":true,"compiled":false}),serde_json::json!({"name":"track-c","title":"初","performer":"藤田琴音","kind":"general","cached":false,"compiled":false}),serde_json::json!({"name":"track-d","title":"光景","performer":"冰渡香名江","kind":"general","cached":true,"compiled":false})]}
 #[test]
 fn audio_filters_keep_absent_sources_and_uncached_sources_distinct() {
     let mp3_only = serde_json::json!({"kind":"general","md5":"digest","cached":false,
         "compiled":true,"player_mp3_name":"song.mp3","player_mp3_cached":true});
     let mp3_missing = serde_json::json!({"kind":"general","cached":true,"player_mp3_name":"song.mp3"});
     let live = serde_json::json!({"kind":"live","cached":true});
     let filter = Filter { awb:2, wav:1, mp3:1, ..Default::default() };
     assert!(filter.matches(&mp3_only));
     assert!(!filter.matches(&mp3_missing));
     assert!(!filter.matches(&live));
     assert!(Filter { awb:1, mp3:2, ..Default::default() }.matches(&mp3_missing));
     assert!(Filter { awb:3, mp3:3, ..Default::default() }.matches(&live));
     assert!(!Filter { mp3:2, ..Default::default() }.matches(&live));
 }
 #[test] fn missing_song_metadata_uses_shared_display_values() {
    let song=serde_json::json!({"name":"scene-004.awb","performer":"  ","kind":"bgm"});
    assert_eq!(artist(&song),"游戏本体");
    assert_eq!(song_title(&song),"scene-004");
    assert!(matches_artist(&song,"游戏本体"));
    assert_eq!(field(&song,"performer"),"  ");
 }
 #[test] fn filters_intersect_artist_title_version_and_state(){let data=fixture();let mut f=Filter{search:String::new(),artist:"冰渡香名江".into(),title:"初".into(),..Default::default()};assert_eq!(data.iter().filter(|s|f.matches(s)).count(),2);f.kind=2;assert_eq!(data.iter().filter(|s|f.matches(s)).count(),1);f.wav=1;assert_eq!(data.iter().filter(|s|f.matches(s)).count(),0);f.kind=0;assert_eq!(data.iter().filter(|s|f.matches(s)).count(),1);f.search="光景".into();assert_eq!(data.iter().filter(|s|f.matches(s)).count(),0);assert_eq!(options(&data,true).len(),3);assert_eq!(options(&data,false).len(),3);assert_eq!(artist(&serde_json::json!({"performer":""})),"游戏本体");}
 #[test] fn batch_scope_uses_checked_resources_and_preserves_game_cache(){
   let songs=vec![serde_json::json!({"name":"a","md5":"same","cached":true,"compiled":true,"own_cached":true}),serde_json::json!({"name":"alias","md5":"same","cached":true,"compiled":true,"own_cached":true}),serde_json::json!({"name":"game","md5":"game","cached":true,"compiled":false,"own_cached":false,"game_cached":true}),serde_json::json!({"name":"remote","md5":"remote","cached":false,"compiled":false})];
   let checked:HashSet<String>=["a","alias","game","remote"].into_iter().map(String::from).collect();
   assert_eq!(bulk_jobs(&songs,&checked,BulkAction::RemoveRaw),vec![("a".into(),"same".into(),0)]);
   assert_eq!(bulk_jobs(&songs,&checked,BulkAction::Compile),vec![("game".into(),"game".into(),0)]);
   assert_eq!(bulk_jobs(&songs,&checked,BulkAction::Download),vec![("remote".into(),"remote".into(),0)]);
   assert!(bulk_jobs(&songs,&HashSet::new(),BulkAction::RemoveRaw).is_empty());
 }
 #[test] fn header_and_player_expand_at_supported_sizes(){
   platform::configure_font_fallback();
   let window=MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
   slint::platform::set_platform(Box::new(TestPlatform{window:window.clone()})).unwrap();
   // Exercise the actual software renderer. YaHei has no U+2200; its fallback
   // must draw the same glyph as an explicit Segoe UI Symbol font request.
   let probe=FontFallbackProbe::new().unwrap();probe.show().unwrap();window.set_size(PhysicalSize::new(200,60));
   let glyph_shape=|pixels:&[Rgb8Pixel]|{let ink:Vec<(usize,usize)>=pixels.iter().enumerate().filter(|(_,p)|p.r>128&&p.g>128&&p.b>128).map(|(i,_)|(i%200,i/200)).collect();assert!(ink.len()>50,"U+2200 must render through the symbol fallback");let left=ink.iter().map(|(x,_)|*x).min().unwrap();let top=ink.iter().map(|(_,y)|*y).min().unwrap();ink.into_iter().map(|(x,y)|(x-left,y-top)).collect::<Vec<_>>()};
   let mut pixels=vec![Rgb8Pixel::default();200*60];window.draw_if_needed(|renderer|{renderer.render(&mut pixels,200);});let fallback=glyph_shape(&pixels);
   probe.set_family("Segoe UI Symbol".into());slint::platform::update_timers_and_animations();window.draw_if_needed(|renderer|{renderer.render(&mut pixels,200);});assert_eq!(fallback,glyph_shape(&pixels));
   probe.set_family("Microsoft YaHei UI".into());probe.set_sample("∀ﾟ".into());slint::platform::update_timers_and_animations();window.draw_if_needed(|renderer|{renderer.render(&mut pixels,200);});let mixed=glyph_shape(&pixels);
   probe.set_family("Yu Gothic Medium".into());slint::platform::update_timers_and_animations();window.draw_if_needed(|renderer|{renderer.render(&mut pixels,200);});assert_eq!(mixed,glyph_shape(&pixels),"mixed symbol/kana cluster must select a font covering both characters");probe.hide().unwrap();drop(probe);
   let ui=MusicWindow::new().unwrap();let (tx,_rx)=mpsc::channel();let mut data=fixture();for i in 0..40 {data.push(serde_json::json!({"name":format!("scroll-test-{i}"),"title":"滚动列表中的歌曲版本","performer":format!("演唱者姓名 {i:02}"),"kind":"general","cached":true,"compiled":false}));}let mut st=State{art:Default::default(),pending_play:None,songs:data,selected:"track-a".into(),playing_name:"track-a".into(),playing_track:1,playing_mp3:false,checked:HashSet::new(),excluded_tracks:HashSet::new(),expanded_tracks:None,pending_delete:None,multi_mode:false,busy:false,player:preview::Player::new(),tx,alive:Arc::new(AtomicBool::new(true))};st.render(&ui);ui.show().unwrap();
   assert!(!ui.get_multi_mode());assert_eq!(ui.get_checked_count(),0);
   st.action(&ui,"check","track-a");assert!(st.checked.is_empty());
   ui.set_filter_open(true);st.action(&ui,"multi-toggle","");assert!(st.checked.is_empty());
   st.action(&ui,"check","track-a");st.action(&ui,"check","track-b");assert_eq!(st.checked.len(),2);
   st.action(&ui,"clear-checks","");assert!(ui.get_multi_mode());assert!(ui.get_filter_open());assert!(st.checked.is_empty());
   ui.set_kind_index(2);st.action(&ui,"filter","");st.action(&ui,"check-visible","1");assert_eq!(st.checked,HashSet::from(["track-b".to_string()]));
   ui.set_awb_filter(1);ui.set_wav_filter(2);ui.set_mp3_filter(3);
   st.action(&ui,"clear-filter","");assert_eq!((ui.get_awb_filter(),ui.get_wav_filter(),ui.get_mp3_filter()),(0,0,0));assert!(ui.get_filter_open());assert_eq!(ui.get_kind_index(),0);assert!(st.checked.contains("track-b"));
   st.action(&ui,"multi-toggle","");assert!(!ui.get_multi_mode());assert!(st.checked.is_empty());assert!(ui.get_filter_open());ui.set_filter_open(false);
   let actions=Rc::new(RefCell::new(Vec::<String>::new()));let recorded=actions.clone();ui.on_action(move|a,_|recorded.borrow_mut().push(a.to_string()));
   ui.set_resource("sud_music_general_hkne-001-hkne_game-inst.awb".into());
   for theme in [2] {slint::platform::update_timers_and_animations();
   for (w,h) in [(1040,660),(1280,800),(1920,1080)] {
     window.set_size(PhysicalSize::new(w,h));let mut pixels=vec![Rgb8Pixel::default();(w*h) as usize];
     window.draw_if_needed(|renderer|{renderer.render(&mut pixels,w as usize);});
     if w==1280 {
         let save_preview = |label:&str, pixels:&[Rgb8Pixel]| {
             if let Some(path)=std::env::var_os("GAKU_MUSIC_LAYOUT_SNAPSHOT") {
                 let file=std::fs::File::create(std::path::PathBuf::from(path).with_file_name(label)).unwrap();
                 let mut encoder=png::Encoder::new(file,w,h);
                 encoder.set_color(png::ColorType::Rgb);
                 encoder.set_depth(png::BitDepth::Eight);
                 let bytes:Vec<u8>=pixels.iter().flat_map(|p|[p.r,p.g,p.b]).collect();
                 encoder.write_header().unwrap().write_image_data(&bytes).unwrap();
             }
         };
         save_preview(&format!("approved-theme-{theme}.png"), &pixels);
         if std::env::var_os("GAKU_ART_FIXTURE").is_some(){
             let mut pictures=art::load();
             let name="sud_music_live_hmsz-006-hmsz_true-001";
             for _ in 0..3000 {
                 st.art.update(&mut pictures,name);
                 if st.art.preview(name,true).size().width>0 {break}
                 std::thread::sleep(Duration::from_millis(10));
             }
             assert!(st.art.preview(name,true).size().width>0);
             let old=st.songs[1].clone();
             st.songs[1]=serde_json::json!({"name":name,"kind":"live","title":"海奏ララバイ","performer":"秦谷美铃","cached":true,"native_cached":true});
             st.selected=name.into();
             st.render(&ui);
             slint::platform::update_timers_and_animations();
             window.draw_if_needed(|renderer|{renderer.render(&mut pixels,w as usize);});
             save_preview("music-art.png",&pixels);
             let multi="sud_music_live_hski-001-hski_true-001";
             for _ in 0..3000 {
                 st.art.update(&mut pictures,multi);
                 if st.art.position(multi).1==5 {break}
                 std::thread::sleep(Duration::from_millis(10));
             }
             assert_eq!(st.art.position(multi),(1,5));
             st.songs[1]=serde_json::json!({"name":multi,"kind":"live","title":"Fighting My Way","performer":"花海咲季","cached":true,"native_cached":true});
             st.selected=multi.into();
             st.render(&ui);
             st.action(&ui,"next-background","");
             assert_eq!(ui.get_background_step().as_str(),"2/5");
             slint::platform::update_timers_and_animations();
             window.draw_if_needed(|renderer|{renderer.render(&mut pixels,w as usize);});
             save_preview("music-switch.png",&pixels);
             st.action(&ui,"previous-background","");
             assert_eq!(ui.get_background_step().as_str(),"1/5");
             st.songs[1]=old;
             st.selected="track-b".into();
             st.render(&ui);
         }
         let original=st.songs[1].clone();
         st.songs[1]=serde_json::json!({"name":"track-b","kind":"bgm","title":"剧情 BGM · all-001-atbm_normal-004","cached":true,"native_cached":true});
         st.render(&ui);
         let selected=ui.get_songs().iter().find(|row|row.selected).unwrap();
         assert_eq!(selected.title,ui.get_detail_title());
         assert_eq!(selected.subtitle.as_str(),"游戏本体");
         assert!(ui.get_detail_subtitle().starts_with("游戏本体"));
         window.draw_if_needed(|renderer|{renderer.render(&mut pixels,w as usize);});
         save_preview("music-bgm.png",&pixels);
         st.songs[1]=original;
         st.render(&ui);
     }
     assert!((ui.get_layout_search_center()-w as f32/2.0).abs()<1.0,"search must be centered in the window");assert!((ui.get_layout_left_height()-ui.get_layout_list_height()).abs()<1.0,"library cards must have equal height");
     assert!(ui.get_layout_progress_width()>=120.0,"progress must remain usable");
     assert!((ui.get_layout_play_center()-ui.get_layout_progress_center()).abs()<1.0,"play control and seek track must share a center line");
     assert!(ui.get_layout_footer_bottom()<=h as f32-20.0,"player must fit above status at minimum size");
     if w>=1280 {assert!(ui.get_layout_progress_width()>600.0,"progress should use available width");}
   }}
   use slint::platform::{WindowEvent,PointerEventButton};use slint::LogicalPosition;
   let click=|x:f32,y:f32|{ui.invoke_pointer_down(x,y);let position=LogicalPosition::new(x,y);ui.window().dispatch_event(WindowEvent::PointerPressed{position,button:PointerEventButton::Left});ui.window().dispatch_event(WindowEvent::PointerReleased{position,button:PointerEventButton::Left});};
   ui.set_search("初".into());click(960.0,34.0);assert!(ui.get_search_focused());
   click(980.0,34.0);assert!(ui.get_search_focused(),"clicking inside search must retain text editing");
   click(600.0,130.0);assert!(!ui.get_search_focused(),"clicking blank content must release search focus");assert_eq!(ui.get_search().as_str(),"初");
   click(960.0,34.0);assert!(ui.get_search_focused());let before=actions.borrow().len();click(400.0,280.0);assert!(!ui.get_search_focused());assert_eq!(actions.borrow().len(),before+1,"the same outside click must still select the row");assert_eq!(actions.borrow().last().unwrap(),"select");
   click(960.0,34.0);ui.window().dispatch_event(WindowEvent::KeyPressed{text:slint::platform::Key::Escape.into()});assert!(!ui.get_search_focused());assert_eq!(ui.get_search().as_str(),"初");
   click(960.0,34.0);ui.window().dispatch_event(WindowEvent::KeyPressed{text:"\n".into()});assert!(!ui.get_search_focused());assert_eq!(ui.get_search().as_str(),"初");ui.set_search("".into());
   click(1920.0-55.0,34.0);assert!(actions.borrow().iter().any(|a|a=="scan"),"custom controls must deliver pointer clicks");
   click(1920.0-142.0,ui.get_folder_center());assert_eq!(actions.borrow().last().unwrap(),"open-compiled-folder");
   ui.set_playing(true);let seeked=Rc::new(RefCell::new(0.0));let value=seeked.clone();ui.on_seek(move|v|*value.borrow_mut()=v);
   click(12.0+444.0+ui.get_layout_progress_width()*0.7,1080.0-112.0+41.0);assert!(*seeked.borrow()>600.0&&*seeked.borrow()<800.0,"the themed seek track must remain interactive");
   ui.set_playing(false);ui.set_filter_open(true);st.action(&ui,"multi-toggle","");st.action(&ui,"check","track-a");st.action(&ui,"check","track-b");assert_eq!(ui.get_checked_count(),2);assert!(ui.get_multi_mode());
   ui.set_resource("sud_music_general_hkne-001-hkne_game-inst.awb".into());window.set_size(PhysicalSize::new(1280,800));slint::platform::update_timers_and_animations();let mut pixels=vec![Rgb8Pixel::default();1280*800];window.draw_if_needed(|renderer|{renderer.render(&mut pixels,1280);});
   if let Some(path)=std::env::var_os("GAKU_MUSIC_LAYOUT_SNAPSHOT"){let file=std::fs::File::create(std::path::PathBuf::from(path).with_file_name("approved-multi.png")).unwrap();let mut encoder=png::Encoder::new(file,1280,800);encoder.set_color(png::ColorType::Rgb);encoder.set_depth(png::BitDepth::Eight);let mut writer=encoder.write_header().unwrap();let bytes:Vec<u8>=pixels.iter().flat_map(|p|[p.r,p.g,p.b]).collect();writer.write_image_data(&bytes).unwrap();}
   window.set_size(PhysicalSize::new(1280,800));
   let original="奇迹正是现在(ﾟ∀ﾟ)！";st.action(&ui,"multi-toggle","");ui.set_filter_open(false);st.songs[0]["title"]=original.into();st.playing_name="track-a".into();st.selected="track-a".into();st.render(&ui);
   st.action(&ui,"group-mode","0");
   st.action(&ui,"artist-folder","individuals");
   st.action(&ui,"group","冰渡香名江");assert!(ui.get_groups().iter().any(|g|g.selected&&g.key=="冰渡香名江"));
   assert_eq!(ui.get_detail_title().as_str(),original);assert_eq!(ui.get_now_title().as_str(),original);
   st.songs[0]["player_mp3_name"]="track-a.mp3".into();
   st.songs[0]["player_mp3_cached"]=true.into();
   st.render(&ui);
   assert!(ui.get_has_player_mp3() && ui.get_player_mp3_cached());
   st.songs[0]["cached"]=false.into();
   st.render(&ui);
   let row = ui.get_songs().iter().find(|row| row.name == "track-a").unwrap();
   assert_eq!(row.cached, "未缓存");
   assert_eq!(row.compiled, "已编译");
   assert_eq!(row.mp3_cache, "已缓存");
   st.songs[0]["cached"]=true.into();
   st.render(&ui);
   st.action(&ui,"delete-mp3","");
   assert_eq!(ui.get_batch_dialog_confirm_label(), "确认删除 MP3");
   assert!(matches!(st.pending_delete, Some(PendingDeletion::Mp3 { .. })));
   assert!(!st.busy, "opening confirmation must not start deletion");
   st.action(&ui,"batch-dialog-close","");
   assert!(st.pending_delete.is_none());
   assert!(ui.get_batch_dialog_title().is_empty());
   for (w,h) in [(1040,660),(1280,800),(1920,1080)] {
       window.set_size(PhysicalSize::new(w,h));
       slint::platform::update_timers_and_animations();
       assert!((ui.get_layout_detail_height()-ui.get_layout_list_height()).abs()<1.0,
           "MP3 details should use the workspace height without overlapping the player");
   }
   window.set_size(PhysicalSize::new(1280,800));
   assert_eq!(ui.get_source_index(), 0);
   ui.set_source_index(1);
   st.action(&ui,"source","");
   assert_eq!(ui.get_source_index(), 1);
   st.action(&ui,"select","track-b");
   assert!(!ui.get_has_player_mp3());
   st.action(&ui,"select","track-a");
   assert_eq!(ui.get_source_index(), 0);

   st.songs[0]["md5"] = "0123456789abcdef0123456789abcdef".into();
   st.songs[0]["compiled_files"] = serde_json::json!([
       {"track":1,"bytes":120,"modified":1},
       {"track":3,"bytes":300,"modified":2}
   ]);
   st.action(&ui,"compiled-filter","");
   st.action(&ui,"multi-toggle","");
   st.action(&ui,"check","track-a");
   st.action(&ui,"compiled-expand","");
   assert!(ui.get_tracks_expanded());
   assert_eq!(ui.get_compiled_tracks().row_count(),2);
   assert!(ui.get_compiled_tracks().iter().all(|row|row.checked));
   st.action(&ui,"compiled-track","3");
   assert!(!ui.get_compiled_tracks().row_data(1).unwrap().checked);
   assert!(ui.get_bulk_summary().as_str().contains("120 字节"));
   for theme in [2] {slint::platform::update_timers_and_animations();let mut pixels=vec![Rgb8Pixel::default();1280*800];window.draw_if_needed(|renderer|{renderer.render(&mut pixels,1280);});
     if let Some(path)=std::env::var_os("GAKU_MUSIC_LAYOUT_SNAPSHOT"){let file=std::fs::File::create(std::path::PathBuf::from(path).with_file_name(format!("font-fallback-theme-{theme}.png"))).unwrap();let mut encoder=png::Encoder::new(file,1280,800);encoder.set_color(png::ColorType::Rgb);encoder.set_depth(png::BitDepth::Eight);let mut writer=encoder.write_header().unwrap();let bytes:Vec<u8>=pixels.iter().flat_map(|p|[p.r,p.g,p.b]).collect();writer.write_image_data(&bytes).unwrap();}
   }
 }
}
