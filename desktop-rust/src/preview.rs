//! Independent music-library preview. Never changes the system/game volume.
use std::os::windows::ffi::OsStrExt;
use std::path::{Path,PathBuf};
use std::iter::once;

use std::sync::mpsc;
use std::time::Duration;
use windows::core::{implement, Interface, HRESULT, PCWSTR, w};
use windows::Win32::UI::Shell::SHCreateMemStream;
use windows::Win32::Media::MediaFoundation::{
    MFCreateMFByteStreamOnStream, IMFAttributes, MF_BYTESTREAM_CONTENT_TYPE, MF_BYTESTREAM_ORIGIN_NAME,
    IMFPMediaPlayer, IMFPMediaPlayerCallback, IMFPMediaPlayerCallback_Impl, MFPCreateMediaPlayer,
    MFP_EVENT_HEADER, MFP_EVENT_TYPE, MFP_EVENT_TYPE_MEDIAITEM_SET, MFP_EVENT_TYPE_PLAY,
    MFP_EVENT_TYPE_PLAYBACK_ENDED, MFP_OPTION_FREE_THREADED_CALLBACK, MFP_POSITIONTYPE_100NS,
};
use windows::Win32::System::Com::{
    CoInitializeEx, CoUninitialize, COINIT_APARTMENTTHREADED,
    StructuredStorage::{PROPVARIANT, PropVariantClear, PropVariantToInt64},
};
use windows::Win32::System::Variant::VT_I8;

#[link(name="kernel32")]
extern "system" {fn MoveFileExW(from:*const u16,to:*const u16,flags:u32)->i32;}
fn wide(s:&std::ffi::OsStr)->Vec<u16>{s.encode_wide().chain(once(0)).collect()}
fn config_path()->Result<PathBuf,String>{Ok(super::music::game_root()?.join("GakuLoader/Configs/gakuactors/music-player.json"))}
pub fn load_volume()->u32 {
    let Ok(path)=config_path() else{return 100};
    std::fs::read(path).ok().and_then(|v|serde_json::from_slice::<serde_json::Value>(&v).ok())
        .and_then(|v|v.get("preview_volume").and_then(|n|n.as_u64())).filter(|n|*n<=100).unwrap_or(100) as u32
}
pub fn save_volume(volume:u32)->Result<(),String> {
    if volume>100{return Err("音量超出范围".into());}
    save_setting("preview_volume",volume.into())
}
fn save_setting(key:&str,value:serde_json::Value)->Result<(),String>{
    let path=config_path()?;let parent=path.parent().ok_or("配置目录无效")?;
    std::fs::create_dir_all(parent).map_err(|e|format!("无法保存音量：{e}"))?;
    let stamp=std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_nanos();
    let temp=parent.join(format!("music-player-{}-{stamp}.tmp",std::process::id()));
    let mut data=match std::fs::read(&path){Ok(bytes)=>serde_json::from_slice::<serde_json::Value>(&bytes).map_err(|_|"音量配置文件格式无效，未覆盖。".to_string())?,Err(e) if e.kind()==std::io::ErrorKind::NotFound=>serde_json::json!({}),Err(e)=>return Err(format!("无法读取音量配置：{e}"))};
    let object=data.as_object_mut().ok_or("播放器配置文件格式无效，未覆盖。")?;object.insert(key.into(),value);
    let bytes=serde_json::to_vec(&data).map_err(|e|e.to_string())?;
    std::fs::write(&temp,bytes).map_err(|e|format!("无法保存音量：{e}"))?;
    if unsafe{MoveFileExW(wide(temp.as_os_str()).as_ptr(),wide(path.as_os_str()).as_ptr(),0x1|0x8)}==0 {
        let e=std::io::Error::last_os_error();let _=std::fs::remove_file(&temp);return Err(format!("无法保存音量：{e}"));
    }
    Ok(())
}
#[implement(IMFPMediaPlayerCallback)]
struct PreviewEvents(mpsc::Sender<(MFP_EVENT_TYPE, HRESULT)>);

impl IMFPMediaPlayerCallback_Impl for PreviewEvents_Impl {
    fn OnMediaPlayerEvent(&self, header: *const MFP_EVENT_HEADER) {
        // Media Foundation owns the event and keeps it valid during this callback.
        if let Some(event) = unsafe { header.as_ref() } {
            let _ = self.0.send((event.eEventType, event.hrEvent));
        }
    }
}

struct ComApartment(bool);

impl ComApartment {
    fn enter() -> Result<Self, String> {
        let result = unsafe { CoInitializeEx(None, COINIT_APARTMENTTHREADED) };
        // The thread may already have a COM apartment with a different model.
        if result.0 as u32 == 0x80010106 { return Ok(Self(false)); }
        result.ok().map_err(playback_error)?;
        Ok(Self(true))
    }
}

impl Drop for ComApartment {
    fn drop(&mut self) {
        if self.0 { unsafe { CoUninitialize(); } }
    }
}

fn playback_error(error: windows::core::Error) -> String {
    format!("Windows 音频播放失败：{error}")
}

struct MediaPlayback {
    player: IMFPMediaPlayer,
    events: mpsc::Receiver<(MFP_EVENT_TYPE, HRESULT)>,
    _apartment: ComApartment,
}

impl MediaPlayback {
    fn open(path: &Path, volume: u32) -> Result<(Self, u32), String> {
        Self::start(Some(path), &[], false, volume)
    }

    fn start(path: Option<&Path>, audio: &[u8], mp3: bool, volume: u32) -> Result<(Self, u32), String> {
        let apartment = ComApartment::enter()?;
        let (sender, events) = mpsc::channel();
        let callback: IMFPMediaPlayerCallback = PreviewEvents(sender).into();
        let url = path.map(|p| wide(p.as_os_str()));
        let mut player = None;
        unsafe {
            MFPCreateMediaPlayer(url.as_ref().map_or(PCWSTR::null(), |s| PCWSTR(s.as_ptr())), false, MFP_OPTION_FREE_THREADED_CALLBACK,
                &callback, None, Some(&mut player)).map_err(playback_error)?;
        }
        let media = Self {
            player: player.ok_or("Windows 没有创建音频播放器。")?,
            events,
            _apartment: apartment,
        };
        if path.is_none() {
            if audio.is_empty() || audio.len() > u32::MAX as usize { return Err("音频长度无效。".into()); }
            // SHCreateMemStream copies the bytes. The media item owns the stream
            // after SetMediaItem, so Shutdown releases it even on early stop.
            unsafe {
                let stream = SHCreateMemStream(Some(audio)).ok_or("无法创建音频内存流。")?;
                let bytes = MFCreateMFByteStreamOnStream(&stream).map_err(playback_error)?;
                let attrs: IMFAttributes = bytes.cast().map_err(playback_error)?;
                attrs.SetString(&MF_BYTESTREAM_CONTENT_TYPE, if mp3 { w!("audio/mpeg") } else { w!("audio/wav") }).map_err(playback_error)?;
                attrs.SetString(&MF_BYTESTREAM_ORIGIN_NAME, if mp3 { w!("preview.mp3") } else { w!("preview.wav") }).map_err(playback_error)?;
                let mut item = None;
                media.player.CreateMediaItemFromObject(&bytes, true, 0, Some(&mut item)).map_err(playback_error)?;
                media.player.SetMediaItem(&item.ok_or("无法创建音频播放项。")?).map_err(playback_error)?;
            }
        }
        media.wait_for(MFP_EVENT_TYPE_MEDIAITEM_SET)?;
        let length = unsafe { media.player.GetDuration(&MFP_POSITIONTYPE_100NS) };
        let length = media_time(length.map_err(playback_error)?)?;
        media.set_volume(volume)?;
        unsafe { media.player.Play().map_err(playback_error)?; }
        media.wait_for(MFP_EVENT_TYPE_PLAY)?;
        Ok((media, length))
    }

    fn wait_for(&self, expected: MFP_EVENT_TYPE) -> Result<(), String> {
        let deadline = std::time::Instant::now() + Duration::from_secs(4);
        while let Ok((event, status)) = self.events.recv_timeout(deadline.saturating_duration_since(std::time::Instant::now())) {
            status.ok().map_err(playback_error)?;
            if event == expected { return Ok(()); }
        }
        Err("等待 Windows 音频播放器超时。".into())
    }

    fn set_volume(&self, value: u32) -> Result<(), String> {
        unsafe { self.player.SetVolume(value as f32 / 100.0).map_err(playback_error) }
    }
}

impl Drop for MediaPlayback {
    fn drop(&mut self) {
        let _ = unsafe { self.player.Shutdown() };
    }
}

fn media_time(mut value: PROPVARIANT) -> Result<u32, String> {
    let ticks = unsafe { PropVariantToInt64(&value) };
    let _ = unsafe { PropVariantClear(&mut value) };
    Ok((ticks.map_err(playback_error)?.max(0) / 10_000).min(u32::MAX as i64) as u32)
}

pub struct Player {
    pub open: bool,
    pub paused: bool,
    pub volume: u32,
    pub length: u32,
    path: Option<PathBuf>,
    media: Option<MediaPlayback>,
}

impl Player {
    pub fn new() -> Self {
        Self { open: false, paused: false, volume: load_volume(), length: 0, path: None, media: None }
    }

    pub fn set_volume(&mut self, value: u32) -> Result<(), String> {
        let value = value.min(100);
        if let Some(media) = &self.media { media.set_volume(value)?; }
        self.volume = value;
        Ok(())
    }

    pub fn open_and_play(&mut self, path: &Path) -> Result<(), String> {
        self.stop()?;
        let (media, length) = MediaPlayback::open(path, self.volume)?;
        self.media = Some(media);
        self.path = Some(path.to_path_buf());
        self.open = true;
        self.length = length;
        Ok(())
    }

    pub fn play_memory(&mut self, audio: Vec<u8>, mp3: bool) -> Result<(), String> {
        self.stop()?;
        let (media, length) = MediaPlayback::start(None, &audio, mp3, self.volume)?;
        self.media = Some(media);
        self.open = true;
        self.length = length;
        Ok(())
    }

    pub fn toggle_pause(&mut self) -> Result<(), String> {
        let Some(media) = &self.media else { return Ok(()); };
        unsafe {
            if self.paused { media.player.Play() } else { media.player.Pause() }
        }.map_err(playback_error)?;
        self.paused = !self.paused;
        Ok(())
    }

    pub fn seek(&mut self, ms: u32) -> Result<(), String> {
        let Some(media) = &self.media else { return Ok(()); };
        let ticks = i64::from(ms.min(self.length.saturating_sub(1))) * 10_000;
        let mut target = PROPVARIANT::default();
        let value = unsafe { &mut *target.Anonymous.Anonymous };
        value.vt = VT_I8;
        value.Anonymous.hVal = ticks;
        unsafe { media.player.SetPosition(&MFP_POSITIONTYPE_100NS, &target) }.map_err(playback_error)
    }

    pub fn position(&self) -> Option<u32> {
        let media = self.media.as_ref()?;
        media_time(unsafe { media.player.GetPosition(&MFP_POSITIONTYPE_100NS) }.ok()?).ok()
    }

    pub fn finished(&self) -> bool {
        self.media.as_ref().is_some_and(|media| media.events.try_iter()
            .any(|(event, status)| status.is_err() || event == MFP_EVENT_TYPE_PLAYBACK_ENDED))
    }

    pub fn stop(&mut self) -> Result<(), String> {
        drop(self.media.take());
        self.open = false;
        self.paused = false;
        self.length = 0;
        if let Some(path) = self.path.take() { let _ = std::fs::remove_file(path); }
        Ok(())
    }
}

impl Drop for Player {
    fn drop(&mut self) { let _ = self.stop(); }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn memory_preview_with_local_catalog() {
        use crate::legacy::music;
        use std::sync::atomic::AtomicBool;
        if std::env::var_os("GAKUACTORS_TEST_DESKTOP").is_none() { return; }
        let root = music::game_root().unwrap();
        let songs = music::scan_at(&root).unwrap();
        let general = songs.iter().find(|s| s["name"] == "sud_music_general_all-001-all_game-inst.awb").unwrap();
        let live = songs.iter().find(|s| s["kind"] == "live" && s["cached"] == true).unwrap();
        assert!(general["cached"] == true && general["player_mp3_cached"] == true);
        let mut player = Player::new();
        player.set_volume(0).unwrap();
        let cancelled = AtomicBool::new(false);
        for (song, mp3) in [(general,false),(general,true),(live,false),(general,false)] {
            let started = std::time::Instant::now();
            let bytes = music::playback_bytes(song, mp3, &cancelled).unwrap();
            println!("{} mp3={mp3} {} bytes in {:?}", song["name"], bytes.len(), started.elapsed());
            if !mp3 && song == general {
                if let Some(reference) = std::env::var_os("GAKUACTORS_TEST_REFERENCE") {
                    let wave = std::fs::read(reference).unwrap();
                    assert_eq!(bytes.len(), wave.len());
                    assert!(bytes[44..] == wave[44..], "PCM differs from vgmstream export");
                }
            }
            player.play_memory(bytes, mp3).unwrap();
            assert!(player.path.is_none() && player.length > 1500);
            std::thread::sleep(Duration::from_millis(250));
            assert!(player.position().unwrap() > 0);
            player.toggle_pause().unwrap();
            player.seek(1000).unwrap();
            player.toggle_pause().unwrap();
            std::thread::sleep(Duration::from_millis(300));
            assert!(player.position().unwrap() >= 1000);
        }
        player.seek(player.length - 400).unwrap();
        let deadline = std::time::Instant::now() + Duration::from_secs(4);
        while !player.finished() {
            assert!(std::time::Instant::now() < deadline, "end-of-track event");
            std::thread::sleep(Duration::from_millis(30));
        }
        player.stop().unwrap();
        assert!(player.media.is_none() && !player.open && player.length == 0);
    }

    #[test]
    fn windows_plays_verified_mp3_when_fixture_is_provided() {
        let Some(path) = std::env::var_os("GAKUACTORS_TEST_MP3") else { return; };
        let path = Path::new(&path);
        let (media, length) = MediaPlayback::open(path, 0).unwrap();
        assert!(length > 1_000);
        std::thread::sleep(Duration::from_millis(300));
        let position = unsafe { media.player.GetPosition(&MFP_POSITIONTYPE_100NS) }.unwrap();
        assert!(media_time(position).unwrap() > 0);
        unsafe { media.player.Pause().unwrap(); }
        let mut player = Player { open: true, paused: true, volume: 0, length, path: None, media: Some(media) };
        player.seek(1_000).unwrap();
        player.toggle_pause().unwrap();
        std::thread::sleep(Duration::from_millis(300));
        assert!(player.position().unwrap() >= 1_000);
    }
}
