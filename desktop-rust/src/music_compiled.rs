use super::{artist, field, music, song_title, variant};
use serde_json::Value;
use std::collections::HashSet;
use std::fs::{self, File, OpenOptions};
use std::io::{self, ErrorKind};
use std::path::{Path, PathBuf};

#[derive(Clone)]
pub(super) struct Job {
    pub digest: String,
    pub file: music::CompiledFile,
    pub title: String,
    pub performer: String,
    pub version: String,
}

pub(super) fn version_label(song: &Value) -> String {
    format!("{} · {} · {}", song_title(song), artist(song), variant(song))
}

pub(super) fn selection(
    songs: &[Value], checked: &HashSet<String>, excluded: &HashSet<(String, usize)>,
) -> Vec<Job> {
    let mut jobs = Vec::new();
    for song in songs {
        let name = field(song, "name");
        if !checked.contains(name) { continue; }
        let digest = field(song, "md5");
        if digest.len() != 32 || !digest.bytes().all(|b| b.is_ascii_hexdigit()) { continue; }
        for file in music::compiled_tracks(song) {
            if !(1..=4096).contains(&file.track) || excluded.contains(&(name.into(), file.track)) { continue; }
            jobs.push(Job {
                digest: digest.into(), file, title: song_title(song).into(),
                performer: artist(song).into(), version: variant(song).into(),
            });
        }
    }
    jobs
}

pub(super) fn unique(jobs: &[Job]) -> Vec<&Job> {
    let mut seen = HashSet::new();
    jobs.iter().filter(|job| seen.insert((job.digest.as_str(), job.file.track))).collect()
}

pub(super) fn bytes(value: u64) -> String {
    if value >= 1_073_741_824 { format!("{:.2} GiB", value as f64 / 1_073_741_824.0) }
    else if value >= 1_048_576 { format!("{:.2} MiB", value as f64 / 1_048_576.0) }
    else if value >= 1024 { format!("{:.1} KiB", value as f64 / 1024.0) }
    else { format!("{value} 字节") }
}

impl Job {
    pub fn source(&self, game: &Path) -> PathBuf {
        music::preview_path(game, &self.digest, self.file.track)
    }

    pub fn delete(&self, game: &Path) -> io::Result<()> {
        let path = self.source(game);
        self.check(&path)?;
        fs::remove_file(path)
    }

    fn check(&self, path: &Path) -> io::Result<()> {
        if music::compiled_file(path, self.file.track) != Some(self.file) {
            return Err(io::Error::new(ErrorKind::InvalidData, "编译文件已变化，请刷新后重试"));
        }
        Ok(())
    }

    pub fn export(&self, game: &Path, destination: &Path) -> io::Result<bool> {
        let source = self.source(game);
        self.check(&source)?;
        let mut input = File::open(source)?;
        let mut output = match OpenOptions::new().write(true).create_new(true).open(destination) {
            Ok(file) => file,
            Err(error) if error.kind() == ErrorKind::AlreadyExists => return Ok(false),
            Err(error) => return Err(error),
        };
        let result = io::copy(&mut input, &mut output).and_then(|copied| {
            if copied == self.file.bytes { output.sync_all() }
            else { Err(io::Error::new(ErrorKind::InvalidData, "导出的大小与编译文件不一致")) }
        });
        drop(output);
        if result.is_err() { let _ = fs::remove_file(destination); }
        result.map(|()| true)
    }
}

fn filename_part(value: &str, fallback: &str, limit: usize) -> String {
    let safe: String = value.chars().take(limit).map(|c| {
        if c.is_control() || "<>:\"/\\|?*".contains(c) { '_' } else { c }
    }).collect();
    let safe = safe.trim().trim_end_matches(['.', ' ']);
    if safe.is_empty() { fallback.into() } else { safe.into() }
}

pub(super) fn export_names(jobs: &[Job]) -> Vec<String> {
    let mut used = HashSet::new();
    jobs.iter().map(|job| {
        let title = filename_part(&job.title, "未命名歌曲", 36);
        let performer = filename_part(&job.performer, "未标注演唱者", 24);
        let version = filename_part(&job.version, "游戏版", 20);
        let stem = format!("{title} - {performer} - {version} - 音轨 {}", job.file.track);
        let mut name = format!("{stem}.wav");
        let mut copy = 2;
        while !used.insert(name.to_lowercase()) {
            name = format!("{stem} ({copy}).wav");
            copy += 1;
        }
        name
    }).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn default_selection_exclusions_and_shared_wave_totals() {
        let digest = "0123456789abcdef0123456789abcdef";
        let song = |name| serde_json::json!({
            "name": name, "md5":digest, "title":"a:b", "performer":"c/d",
            "compiled_files":[{"track":1,"bytes":120,"modified":1},{"track":3,"bytes":200,"modified":2}]
        });
        let songs = [song("a"), song("alias")];
        let checked = HashSet::from(["a".into(), "alias".into()]);
        let all = selection(&songs, &checked, &HashSet::new());
        assert_eq!(all.len(), 4);
        assert_eq!(unique(&all).iter().map(|job| job.file.bytes).sum::<u64>(), 320);
        let partial = selection(&songs, &checked, &HashSet::from([("a".into(), 3), ("alias".into(), 3)]));
        assert_eq!(unique(&partial).len(), 1);
        let names = export_names(&partial);
        assert_eq!(names, ["a_b - c_d - 游戏版 - 音轨 1.wav", "a_b - c_d - 游戏版 - 音轨 1 (2).wav"]);
    }

    #[test]
    fn export_preserves_existing_files_and_delete_touches_compiled_wav_only() {
        let stamp = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap().as_nanos();
        let root = std::env::temp_dir().join(format!("gaku-batch-{}-{stamp}", std::process::id()));
        let digest = "abcdef0123456789abcdef0123456789";
        let wave = music::preview_path(&root, digest, 2);
        let other = music::preview_path(&root, digest, 1);
        let raw = root.join("octo/v1/400").join(digest);
        let dest = root.join("export.wav");
        for file in [&wave, &other, &raw] {
            fs::create_dir_all(file.parent().unwrap()).unwrap();
            fs::write(file, b"RIFF\x04\0\0\0WAVE").unwrap();
        }
        let file = music::compiled_file(&wave, 2).unwrap();
        let job = Job { digest: digest.into(), file, title: "a".into(), performer: "b".into(), version: "c".into() };
        fs::write(&dest, b"keep").unwrap();
        assert!(!job.export(&root, &dest).unwrap());
        assert_eq!(fs::read(&dest).unwrap(), b"keep");
        fs::remove_file(&dest).unwrap();
        assert!(job.export(&root, &dest).unwrap());
        assert_eq!(fs::read(&dest).unwrap(), fs::read(&wave).unwrap());
        fs::write(&wave, b"RIFF\x04\0\0\0WAVEextra").unwrap();
        assert!(job.delete(&root).is_err());
        let job = Job { file: music::compiled_file(&wave, 2).unwrap(), ..job };
        job.delete(&root).unwrap();
        assert!(!wave.exists() && other.exists() && raw.exists() && dest.exists());
        fs::remove_dir_all(root).unwrap();
    }
}
