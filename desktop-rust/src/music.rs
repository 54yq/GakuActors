//! Local Octo music index, verified downloads and WAV export.
use std::os::windows::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::time::{Duration, Instant};
use serde_json::Value;

pub(crate) const SCRIPT: &str = include_str!("music_catalog.py");
const NO_WINDOW: u32 = 0x08000000;

fn desktop_dir() -> Result<PathBuf, String> {
    #[cfg(test)]
    if let Some(dir) = std::env::var_os("GAKUACTORS_TEST_DESKTOP") { return Ok(dir.into()); }
    let exe = std::env::current_exe().map_err(|e| format!("无法定位桌面程序：{e}"))?;
    exe.parent().map(Path::to_path_buf).ok_or_else(|| "无法定位桌面程序目录。".into())
}

pub(crate) fn python_command() -> Result<Command, String> {
    let python = desktop_dir()?.join("runtime/python.exe");
    if !python.is_file() {
        return Err("缺少随包的 runtime/python.exe，请完整解压 GakuActors 桌面包。".into());
    }
    let mut command = Command::new(python);
    command.args(["-I", "-B", "-X", "utf8"]).creation_flags(NO_WINDOW);
    Ok(command)
}

fn resolve_game_path(exe_dir: &Path, path: &Path) -> Result<PathBuf,String> {
    let joined = if path.is_absolute() { path.to_path_buf() } else { exe_dir.join(path) };
    std::path::absolute(joined).map_err(|e| format!("无法解析游戏目录：{e}"))
}

pub fn game_root() -> Result<PathBuf,String> {
    let exe = std::env::current_exe().map_err(|e| e.to_string())?;
    let exe_dir = exe.parent().ok_or("无法定位程序目录")?;
    let configured = std::fs::read_to_string(exe_dir.join("game-root.txt")).ok()
        .map(|v|v.trim().trim_start_matches('\u{feff}').to_owned()).filter(|v|!v.is_empty());
    let root = if let Some(path) = std::env::var_os("GAKUACTORS_GAME_ROOT").filter(|v| !v.is_empty()) {
        resolve_game_path(exe_dir, Path::new(&path))?
    } else if let Some(path) = configured {
        resolve_game_path(exe_dir, Path::new(&path))?
    } else {
        let standard = exe_dir.parent().ok_or("无法定位游戏目录")?;
        if standard.join("gakumas.exe").is_file() { standard.to_path_buf() } else {
            standard.parent().ok_or("无法定位游戏目录")?.to_path_buf()
        }
    };
    if !root.join("octo/pdb/400").is_dir() { return Err("游戏资源清单不存在。".into()); }
    Ok(root)
}

fn catalog_command(root: &Path, args: &[&std::ffi::OsStr], cancel: Option<&std::sync::atomic::AtomicBool>) -> Result<std::process::Output,String> {
    use std::io::Write;
    use std::process::Stdio;
    let mut cmd = python_command()?;
    let decoder = desktop_dir()?.join("GakuActors.Vgmstream/vgmstream-cli.exe");
    // Keep the embedded script outside the Windows command line length limit.
    cmd.args(["-c", "import sys; exec(sys.stdin.buffer.read())"])
        .arg("--game").arg(root).arg("--decoder").arg(decoder).args(args);
    let mut child = cmd.stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::piped())
        .spawn().map_err(|e| format!("无法启动音频工具：{e}"))?;
    let sent = child.stdin.take().unwrap().write_all(SCRIPT.as_bytes());
    let output = if let Some(cancel) = cancel {
        // UnityPy may still be loading a Live bundle when the user switches.
        // Drain both pipes while watching just this read-only decoder process.
        use std::io::Read;
        let mut stdout = child.stdout.take().unwrap();
        let mut stderr = child.stderr.take().unwrap();
        let mut audio = Vec::new();
        let mut errors = Vec::new();
        let status = std::thread::scope(|scope| -> std::io::Result<_> {
            let out = scope.spawn(|| stdout.read_to_end(&mut audio));
            let err = scope.spawn(|| stderr.read_to_end(&mut errors));
            let status = loop {
                if let Some(status) = child.try_wait()? { break status; }
                if cancel.load(std::sync::atomic::Ordering::Acquire) {
                    let _ = child.kill();
                    break child.wait()?;
                }
                std::thread::sleep(Duration::from_millis(15));
            };
            out.join().unwrap()?;
            err.join().unwrap()?;
            Ok(status)
        }).map_err(|e| e.to_string())?;
        std::process::Output { status, stdout: audio, stderr: errors }
    } else {
        child.wait_with_output().map_err(|e| e.to_string())?
    };
    sent.map_err(|e| e.to_string())?;
    Ok(output)
}

fn checked_bytes(output: std::process::Output) -> Result<Vec<u8>, String> {
    if !output.status.success() {
        let err = String::from_utf8_lossy(&output.stderr);
        return Err(format!("音频处理失败：{}", err.lines().last().unwrap_or("未知错误")));
    }
    Ok(output.stdout)
}

fn run_at(root: &Path, args: &[&std::ffi::OsStr]) -> Result<String,String> {
    String::from_utf8(checked_bytes(catalog_command(root, args, None)?)?).map_err(|e| e.to_string())
}

pub fn scan() -> Result<Vec<Value>,String> {
    let root = game_root()?;
    let args = ["--json".as_ref(), "-".as_ref(), "--refresh-compiled".as_ref()];
    let mut songs = scan_catalog(&root, &args)?;
    let mut fetched = false;
    for song in &mut songs {
        if song["cache_update_needs_download"] != true { continue; }
        let Some(name) = song["name"].as_str() else { continue };
        match download_at(&root, name) {
            Ok(()) => fetched = true,
            Err(error) => {song["cache_update_error"] = error.into();break;}
        }
    }
    if fetched { scan_catalog(&root, &args) } else { Ok(songs) }
}

pub fn scan_at(root: &Path) -> Result<Vec<Value>,String> {
    scan_catalog(root, &["--json".as_ref(), "-".as_ref()])
}

fn scan_catalog(root: &Path, args: &[&std::ffi::OsStr]) -> Result<Vec<Value>, String> {
    let data = run_at(root, args)?;
    let catalog: Value = serde_json::from_str(&data).map_err(|e| format!("清单格式错误：{e}"))?;
    let mut songs=catalog["songs"].as_array().cloned().ok_or("清单缺少歌曲列表")?;
    refresh_many_at(root, &mut songs);
    Ok(songs)
}
fn valid_digest(digest:&str)->bool {digest.len()==32 && digest.bytes().all(|b|b.is_ascii_hexdigit())}
fn raw_path(root:&Path,digest:&str)->PathBuf {root.join("GakuLoader/Cache/gakuactors/music").join(digest)}
fn legacy_preview_path(root: &Path, digest: &str, track: usize) -> PathBuf {
    let filename = if track <= 1 { format!("{digest}.wav") } else { format!("{digest}-track-{track}.wav") };
    compiled_directory(root).join(filename)
}

pub(crate) fn preview_path(root: &Path, digest: &str, track: usize) -> PathBuf {
    let dir = compiled_directory(root);
    let legacy = legacy_preview_path(root, digest, track);
    if valid_wav(&legacy) { return legacy; }
    let suffix = format!(" [{}].wav", legacy.file_stem().unwrap_or_default().to_string_lossy());
    std::fs::read_dir(&dir).into_iter().flatten().flatten()
        .filter(|entry| entry.file_name().to_string_lossy().ends_with(&suffix))
        .map(|entry| entry.path()).filter(|path| valid_wav(path)).min().unwrap_or(legacy)
}

pub(crate) fn compiled_directory(root: &Path) -> PathBuf {
    root.join(r"GakuLoader\Cache\gakuactors\music-preview-v1")
}

pub(crate) fn compiled_folder_for_shell(root: &Path) -> Result<PathBuf, String> {
    let directory = compiled_directory(root);
    std::path::absolute(directory).map_err(|error| format!("无法解析编译音频文件夹：{error}"))
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub(crate) struct CompiledFile {
    pub track: usize,
    pub bytes: u64,
    pub modified: u64,
}

pub(crate) fn compiled_file(path: &Path, track: usize) -> Option<CompiledFile> {
    let info = std::fs::symlink_metadata(path).ok()?;
    if !info.file_type().is_file() || !valid_wav(path) { return None; }
    let modified = info.modified().ok()?.duration_since(std::time::UNIX_EPOCH).ok()?;
    Some(CompiledFile { track, bytes: info.len(), modified: modified.as_nanos().try_into().ok()? })
}

pub(crate) fn compiled_tracks(song: &Value) -> impl Iterator<Item = CompiledFile> + '_ {
    song["compiled_files"].as_array().into_iter().flatten()
        .filter_map(|file| Some(CompiledFile {
            track: usize::try_from(file["track"].as_u64()?).ok()?,
            bytes: file["bytes"].as_u64()?,
            modified: file["modified"].as_u64()?,
        }))
}

fn refresh_many_at(root: &Path, songs: &mut [Value]) {
    let mut files: std::collections::HashMap<String, Vec<CompiledFile>> = Default::default();
    for entry in std::fs::read_dir(compiled_directory(root)).into_iter().flatten().flatten() {
        let name = entry.file_name();
        let Some(stem) = name.to_str().and_then(|name| name.strip_suffix(".wav")) else { continue };
        let identity = stem.rsplit_once(" [").and_then(|(_, tail)| tail.strip_suffix(']')).unwrap_or(stem);
        let (digest, track) = match identity.split_once("-track-") {
            Some((digest, number)) => match number.parse::<usize>() {
                Ok(track) if (2..=4096).contains(&track) && track.to_string() == number => (digest, track),
                _ => continue,
            },
            None => (identity, 1),
        };
        if valid_digest(digest) {
            if let Some(file) = compiled_file(&entry.path(), track) {
                files.entry(digest.to_owned()).or_default().push(file);
            }
        }
    }
    for tracks in files.values_mut() { tracks.sort_unstable_by_key(|file| file.track); }
    for song in songs {
        let tracks = song["md5"].as_str().and_then(|digest| files.get(digest));
        if let Some(highest) = tracks.and_then(|tracks| tracks.last()) {
            song["track_count"] = highest.track.max(track_count(song)).into();
        }
        refresh_at(root, song);
        song["compiled"] = tracks.is_some_and(|files| files.iter().any(|file|
            file.track == selected_track(song).max(1))).into();
        song["compiled_files"] = Value::Array(tracks.into_iter().flatten().map(|file|
            serde_json::json!({"track": file.track, "bytes": file.bytes, "modified": file.modified})
        ).collect());
    }
}

pub(crate) fn refresh_many(songs: &mut [Value]) {
    if let Ok(root) = game_root() { refresh_many_at(&root, songs); }
}

fn awb_track_count(path: &Path) -> Option<usize> {
    use std::io::Read;
    let mut header = [0; 12];
    std::fs::File::open(path).ok()?.read_exact(&mut header).ok()?;
    let count = u32::from_le_bytes(header[8..12].try_into().ok()?) as usize;
    (&header[..4] == b"AFS2" && (1..=4096).contains(&count)).then_some(count)
}

pub fn track_count(song: &Value) -> usize {
    song["track_count"].as_u64().unwrap_or(0) as usize
}

pub fn selected_track(song: &Value) -> usize {
    let count = track_count(song);
    if count == 0 { 0 } else { (song["track"].as_u64().unwrap_or(1) as usize).clamp(1, count) }
}

pub fn refresh_at(root:&Path,song:&mut Value) {
    let digest=song["md5"].as_str().unwrap_or("");
    let raw = raw_path(root, digest);
    let own=valid_digest(digest) && raw.is_file();
    let game_file = ["game_path", "game_flat_path"].into_iter().map(|key| &song[key])
        .chain(song["game_peer_paths"].as_array().into_iter().flatten())
        .filter_map(|value| value.as_str().filter(|p| !p.is_empty()).map(Path::new))
        .find(|p| p.is_file());
    let game=game_file.is_some();
    let count = if song["kind"] == "live" {
        1
    } else {
        game_file.or(own.then_some(raw.as_path())).and_then(awb_track_count).unwrap_or_else(|| track_count(song))
    };
    song["track_count"] = count.into();
    let digest=song["md5"].as_str().unwrap_or("");
    let compiled=valid_digest(digest) && valid_wav(&legacy_preview_path(root, digest, selected_track(song)));
    let registered = |path: &Value, size: &Value| path.as_str().zip(size.as_u64()).is_some_and(|(path,size)| {
        let path = Path::new(path);
        std::fs::metadata(path).is_ok_and(|info| info.is_file() && info.len() == size) &&
            std::fs::metadata(path.with_file_name(".meta")).is_ok_and(|info| info.is_file() && info.len() == 8)
    });
    song["native_cached"] = (registered(&song["game_path"],&song["size"]) &&
        (song["acb_game_path"].is_null() || registered(&song["acb_game_path"],&song["acb_size"]))).into();
    song["player_mp3_cached"] = song["player_mp3_paths"].as_array().is_some_and(|paths|
        paths.iter().any(|path| registered(path,&song["player_mp3_size"]))
    ).into();
    song["cached"]=Value::Bool(own||game);song["own_cached"]=Value::Bool(own);song["game_cached"]=Value::Bool(game);song["compiled"]=Value::Bool(compiled);
}
pub fn refresh(song:&mut Value){if let Ok(root)=game_root(){refresh_at(&root,song);}}
pub fn download(name:&str)->Result<(),String>{download_at(&game_root()?,name)}

pub(crate) fn download_at(root: &Path, name: &str) -> Result<(), String> {
    let connection = match super::pipe::Client::connect_music(root) {
        Ok(connection) => connection,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => {
            let result = run_at(root, &["--download-offline".as_ref(), name.as_ref()]);
            if result.as_ref().is_err_and(|error| error.contains("OCTO_GAME_STARTED")) {
                let connection = super::pipe::Client::connect_music(root)
                    .map_err(|error| format!("游戏已启动，请进入主页后重试：{error}"))?;
                return download_native(root, name, connection);
            }
            return result.map(|_| ());
        }
        Err(error) => return Err(format!("无法连接游戏原生缓存服务，请进入游戏主页并确认 Actors 插件已更新：{error}")),
    };
    download_native(root, name, connection)
}

fn download_native(root: &Path, name: &str, connection: super::pipe::Client) -> Result<(), String> {
    music_cache_request(connection, name, "download")?;
    // Octo writes the metadata asynchronously. Verify both the bytes and its
    // metadata before publishing success to the desktop window.
    for attempt in 0..5 {
        match run_at(root, &["--verify-native".as_ref(), name.as_ref()]) {
            Ok(_) => return Ok(()),
            Err(error) if attempt == 4 || !error.contains("尚未落盘") => return Err(error),
            Err(_) => std::thread::sleep(Duration::from_millis(300)),
        }
    }
    unreachable!()
}

pub fn delete_mp3(name: &str, digest: &str) -> Result<(), String> {
    let root = game_root()?;
    let args = ["--mp3-path".as_ref(), name.as_ref(), "--expect-md5".as_ref(), digest.as_ref()];
    if run_at(&root, &args)?.trim().is_empty() { return Ok(()); }
    let connection = super::pipe::Client::connect_music(&root).map_err(|error| {
        match error.kind() {
            std::io::ErrorKind::NotFound => "游戏未启动。请先启动游戏并进入主页，再删除 MP3 缓存。".into(),
            std::io::ErrorKind::NotConnected => "游戏已启动，但 Actors 插件尚未连接。请进入游戏主页后重试。".into(),
            std::io::ErrorKind::PermissionDenied => "乐库无法访问游戏进程。请用相同的权限级别运行游戏和乐库，再重试。".into(),
            _ => format!("无法连接游戏的 MP3 缓存服务：{error}"),
        }
    })?;
    music_cache_request(connection, name, "delete-mp3")?;
    if run_at(&root, &args)?.trim().is_empty() { Ok(()) }
    else { Err("删除后仍检测到 MP3 缓存，请刷新后重试。".into()) }
}

fn music_cache_request(mut connection: super::pipe::Client, name: &str, action: &str) -> Result<(), String> {
    let mut reply = connection.request(&serde_json::json!({"version":1,"action":action,"song":name}))
        .map_err(|error| format!("无法提交游戏音频缓存请求：{error}"))?;
    let ticket = reply["ticket"].as_u64().ok_or_else(||
        reply["error"].as_str().filter(|e| !e.is_empty()).unwrap_or("游戏未接受原生缓存请求").to_owned())?;
    let deadline = Instant::now() + Duration::from_secs(165);
    loop {
        match reply["status"].as_str() {
            Some("complete") => break,
            Some("queued" | "running") => {}
            _ => return Err(reply["error"].as_str().filter(|e| !e.is_empty())
                .unwrap_or("游戏原生缓存操作失败").to_owned()),
        }
        if Instant::now() >= deadline { return Err("等待游戏缓存操作超时。".into()); }
        std::thread::sleep(Duration::from_millis(300));
        reply = connection.request(&serde_json::json!({"version":1,"action":"status","ticket":ticket}))
            .map_err(|error| format!("游戏原生缓存连接已中断：{error}"))?;
    }
    Ok(())
}
#[path="music_hca.rs"] mod hca;

pub fn playback_bytes(song: &Value, mp3: bool, cancelled: &std::sync::atomic::AtomicBool) -> Result<Vec<u8>, String> {
    use std::sync::atomic::Ordering;
    let root = game_root()?;
    let digest = song["md5"].as_str().filter(|s| valid_digest(s)).ok_or("歌曲标识无效")?;
    let track = selected_track(song);
    if !mp3 {
        let wave = preview_path(&root, digest, track);
        if valid_wav(&wave) {
            return std::fs::read(wave).map_err(|e| e.to_string());
        }
    }
    let data = song.to_string();
    let number = track.to_string();
    let mut args: Vec<&std::ffi::OsStr> = vec!["--preview".as_ref(), data.as_ref(), "--track".as_ref(), number.as_ref()];
    if mp3 { args.push("--mp3".as_ref()); }
    let mut output = catalog_command(&root, &args, Some(cancelled))?;
    if output.status.code() == Some(3) && !cancelled.load(Ordering::Acquire) {
        let name = song[if mp3 { "player_mp3_name" } else { "name" }].as_str().ok_or("音源无效")?;
        download_at(&root, name)?;
        if cancelled.load(Ordering::Acquire) { return Err("已取消".into()); }
        output = catalog_command(&root, &args, Some(cancelled))?;
        if output.status.code() == Some(3) { return Err("音源不可用，请刷新乐库。".into()); }
    }
    let audio = checked_bytes(output)?;
    if mp3 || song["kind"] == "live" { return Ok(audio); }
    hca::decode(audio, cancelled)
}

fn copy_audio(source: &Path, output: &Path) -> Result<(), String> {
    let mut input = std::fs::File::open(source).map_err(|error| error.to_string())?;
    let mut target = std::fs::OpenOptions::new().write(true).create_new(true).open(output)
        .map_err(|error| format!("无法创建音频文件：{error}"))?;
    if let Err(error) = std::io::copy(&mut input, &mut target) {
        drop(target);
        let _ = std::fs::remove_file(output);
        return Err(error.to_string());
    }
    Ok(())
}

pub fn remove_raw(digest:&str)->Result<(),String>{
    remove_raw_at(&game_root()?,digest)
}
fn remove_raw_at(root:&Path,digest:&str)->Result<(),String>{
    if !valid_digest(digest){return Err("缓存标识无效。".into());}
    match std::fs::remove_file(raw_path(root,digest)){Ok(())=>Ok(()),Err(e) if e.kind()==std::io::ErrorKind::NotFound=>Ok(()),Err(e)=>Err(format!("无法删除乐库缓存：{e}"))}
}

// The game cache contains compressed assets, not playback-ready audio. Keep a
// separate decoded cache keyed by the manifest content hash and track.
pub fn prepare_preview(name: &str, digest: &str, output: &Path) -> Result<(),String> {
    prepare_track_preview(name, digest, 0, output)
}
pub fn prepare_track_preview(name: &str, digest: &str, track: usize, output: &Path) -> Result<(),String> {
    let root = game_root()?;
    if !valid_digest(digest) {
        return export_track_at(&root, name, track, output, None).map(|_| ());
    }
    let cache=preview_path(&root, digest, track);
    let dir=cache.parent().expect("preview cache parent");
    if valid_wav(&cache) {
        return copy_audio(&cache, output);
    }
    if cache.exists() && !valid_wav(&cache) {let _=std::fs::remove_file(&cache);}
    let filename = export_track_at(&root,name,track,output,Some(digest))?;
    let cache = dir.join(filename);
    if std::fs::create_dir_all(dir).is_ok() {
        let temp=dir.join(format!("{digest}-{}-{}.tmp",std::process::id(),std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_nanos()));
        if std::fs::copy(output,&temp).is_ok() {let _=std::fs::rename(&temp,&cache);}
        let _=std::fs::remove_file(temp);
    }
    Ok(())
}
fn preview_ready(digest:&str,track:usize)->bool {
    valid_digest(digest) && game_root().is_ok_and(|root|valid_wav(&preview_path(&root,digest,track)))
}
pub fn remove_preview(digest:&str)->Result<(),String> {
    remove_track_preview(digest, 0)
}
pub fn remove_track_preview(digest:&str,track:usize)->Result<(),String> {
    if !valid_digest(digest){return Err("缓存标识无效。".into());}
    let path=preview_path(&game_root()?,digest,track);
    match std::fs::remove_file(path){Ok(())=>Ok(()),Err(e) if e.kind()==std::io::ErrorKind::NotFound=>Ok(()),Err(e)=>Err(format!("无法删除缓存：{e}"))}
}
pub fn prepare(name:&str,digest:&str)->Result<(),String> {
    prepare_track(name,digest,0)
}
pub fn prepare_track(name:&str,digest:&str,track:usize)->Result<(),String> {
    if preview_ready(digest,track){return Ok(());}
    let stamp=std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_nanos();
    let path=std::env::temp_dir().join(format!("gakuactors-prepare-{}-{stamp}.wav",std::process::id()));
    let result=prepare_track_preview(name,digest,track,&path);let _=std::fs::remove_file(path);result?;
    if preview_ready(digest,track){Ok(())}else{Err("音频已转换，但无法保存试听缓存。".into())}
}
fn valid_wav(path:&Path)->bool {
    use std::io::Read;
    let Ok(mut f)=std::fs::File::open(path) else{return false};
    let mut h=[0u8;12];
    f.read_exact(&mut h).is_ok() && &h[..4]==b"RIFF" && &h[8..]==b"WAVE"
        && f.metadata().is_ok_and(|m|m.len()>=u32::from_le_bytes([h[4],h[5],h[6],h[7]]) as u64+8)
}

pub fn export_at(root: &Path, name: &str, output: &Path) -> Result<(),String> {
    export_track_at(root, name, 0, output, None).map(|_| ())
}

fn export_track_at(root: &Path, name: &str, track: usize, output: &Path, expected: Option<&str>) -> Result<String,String> {
    if output.exists() { return Err("目标音频文件已存在。".into()); }
    let mut source = vec![std::ffi::OsStr::new("--source-status"), std::ffi::OsStr::new(name)];
    if let Some(digest) = expected {
        source.extend([std::ffi::OsStr::new("--expect-md5"), std::ffi::OsStr::new(digest)]);
    }
    if run_at(root, &source)?.trim() == "missing" { download_at(root, name)?; }
    let mut args = vec!["--filter".as_ref(), name.as_ref(), "--export".as_ref(), name.as_ref(),
        "--output".as_ref(), output.as_os_str()];
    let track_number = track.to_string();
    if track != 0 {
        args.extend([std::ffi::OsStr::new("--track"), std::ffi::OsStr::new(&track_number)]);
    }
    if let Some(digest) = expected {
        args.extend([std::ffi::OsStr::new("--expect-md5"), std::ffi::OsStr::new(digest)]);
    }
    let reply = run_at(root, &args)?;
    reply.lines().find_map(|line| line.strip_prefix("compiled-name: "))
        .filter(|name| !name.contains(['/', '\\', ':']) && name.ends_with(".wav"))
        .map(str::to_owned).ok_or_else(|| "音频工具未返回编译文件名。".into())
}

#[cfg(test)] mod tests {
    use super::*;
    #[test] fn relative_game_path_tracks_the_executable_after_move() {
        for game in [r"C:\Old Location\Game", r"D:\Moved Game", r"G:\中文 路径\游戏"] {
            let root=PathBuf::from(game);
            let resolved=resolve_game_path(&root.join("GakuActors"),Path::new("..")).unwrap();
            assert_eq!(resolved,root);
            assert_eq!(resolve_game_path(&root.join("GakuActors"),&root).unwrap(),root);
            let folder = compiled_folder_for_shell(&resolved).unwrap();
            assert_eq!(folder, root.join(r"GakuLoader\Cache\gakuactors\music-preview-v1"));
            assert!(!folder.to_string_lossy().contains('/'));
        }
    }
    #[test] fn cache_states_and_deletion_are_independent() {
        let root=std::env::temp_dir().join(format!("gaku-music-state-{}-{}",std::process::id(),std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap().as_nanos()));
        let digest="0123456789abcdef0123456789abcdef";
        let game=root.join("game-cache");let raw=raw_path(&root,digest);let wav=root.join("GakuLoader/Cache/gakuactors/music-preview-v1").join(format!("{digest}.wav"));
        std::fs::create_dir_all(raw.parent().unwrap()).unwrap();std::fs::create_dir_all(wav.parent().unwrap()).unwrap();
        let mut song=serde_json::json!({"md5":digest,"game_path":game.to_string_lossy()});
        refresh_at(&root,&mut song);assert_eq!(song["cached"],false);assert_eq!(song["compiled"],false);
        std::fs::write(&raw,b"resource").unwrap();refresh_at(&root,&mut song);assert_eq!(song["own_cached"],true);assert_eq!(song["compiled"],false);
        std::fs::write(&wav,b"RIFF\x04\x00\x00\x00WAVE").unwrap();refresh_at(&root,&mut song);assert_eq!(song["compiled"],true);
        std::fs::write(&game,b"game").unwrap();remove_raw_at(&root,digest).unwrap();refresh_at(&root,&mut song);
        assert_eq!(song["own_cached"],false);assert_eq!(song["game_cached"],true);assert_eq!(song["cached"],true);assert_eq!(song["compiled"],true);
        assert!(remove_raw_at(&root,"../escape").is_err());assert!(game.is_file());
        std::fs::remove_file(&wav).unwrap();refresh_at(&root,&mut song);assert_eq!(song["compiled"],false);assert_eq!(song["cached"],true);
        std::fs::remove_dir_all(root).unwrap();
    }

    #[test] fn named_wav_is_discoverable_by_hash_and_track() {
        let root = std::env::temp_dir().join(format!("actors-named-wave-{}", std::process::id()));
        let directory = compiled_directory(&root);
        std::fs::create_dir_all(&directory).unwrap();
        let digest = "0123456789abcdef0123456789abcdef";
        let path = directory.join(format!("姬崎莉波 - marble heart (游戏版 · 音轨 2) [{digest}-track-2].wav"));
        std::fs::write(&path, b"RIFF\x04\x00\x00\x00WAVE").unwrap();
        let mut songs = [serde_json::json!({"md5":digest,"track":2})];
        refresh_many_at(&root, &mut songs);
        assert_eq!(preview_path(&root, digest, 2), path);
        assert_eq!(songs[0]["compiled"], true);
        assert_eq!(compiled_tracks(&songs[0]).next().unwrap().track, 2);
        std::fs::remove_file(&path).unwrap();
    }

    #[test] fn game_player_mp3_does_not_mark_the_awb_as_cached() {
        let stamp = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap().as_nanos();
        let root = std::env::temp_dir().join(format!("gaku-music-mp3-{}-{stamp}", std::process::id()));
        std::fs::create_dir_all(&root).unwrap();
        let mp3 = root.join("preview.mp3");
        std::fs::write(&mp3, b"ID3").unwrap();
        std::fs::write(root.join(".meta"), [0; 8]).unwrap();
        let mut song = serde_json::json!({
            "md5":"0123456789abcdef0123456789abcdef", "game_path":root.join("missing.awb"),
            "size":42, "player_mp3_paths":[mp3], "player_mp3_size":3
        });
        refresh_at(&root, &mut song);
        assert_eq!(song["player_mp3_cached"],true);
        assert_eq!(song["game_cached"],false);
        assert_eq!(song["cached"],false);
        assert_eq!(song["native_cached"],false);
        std::fs::remove_dir_all(&root).unwrap();
    }
}
