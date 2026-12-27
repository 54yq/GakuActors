//! Read-only offline browsing from exact official icon names, and a cache of the
//! last authoritative in-game catalog. Never touches Unity outside a scene.
use serde_json::{json, Value};
use std::{collections::{BTreeMap, BTreeSet}, path::Path};
use std::sync::mpsc::{Receiver, RecvTimeoutError};
use std::time::{Duration, Instant};

fn path(game:&Path)->std::path::PathBuf { game.join("GakuLoader/Cache/gakuactors") }
fn read(p:&Path)->Option<Value> { serde_json::from_slice(&std::fs::read(p).ok()?).ok() }
pub fn latest_manifest(game:&Path)->Option<String> {
    std::fs::read_dir(game.join("octo/pdb/400")).ok().into_iter().flatten().flatten().filter_map(|entry| {
        let name=entry.file_name().to_string_lossy().into_owned();let number=name.parse::<u64>().ok()?;
        let meta=std::fs::metadata(entry.path().join("octocacheevai")).ok()?;
        let nanos=meta.modified().ok()?.duration_since(std::time::UNIX_EPOCH).ok()?.as_nanos();
        Some((number,format!("{name}:{}:{nanos}",meta.len())))
    }).max_by_key(|v|v.0).map(|(_,stamp)|stamp)
}
fn manifest(game:&Path)->String {
    let Some(latest)=latest_manifest(game) else{return String::new();};
    let index=read(&path(game).join("model-icons/index.json"));
    if index.is_some_and(|index|index["manifest"].as_str()==Some(latest.as_str())){latest}else{String::new()}
}
pub fn needs_prefetch(game:&Path)->bool {
    let stamp=manifest(game);if stamp.is_empty(){return true;}
    let base=path(game).join("model-icons");let index=read(&base.join("index.json"));let report=read(&base.join("prefetch-report.json"));
    let total=index.as_ref().and_then(|v|v["records"].as_array()).map(|a|a.len() as u64);
    !matches!((total,report), (Some(n),Some(r)) if r["total"].as_u64()==Some(n) && r["ready"].as_u64()==Some(n) && r["failed"].as_u64()==Some(0) && r["manifest"]==stamp)
        || super::legacy::icons::Cache::load(game).has_missing_png()
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Refresh { Startup, Manual, Manifest, Images }

fn retry_delay(round: u32, progressed: bool) -> Duration {
    Duration::from_secs(if progressed { 10 } else { match round { 0 => 60, 1 => 300, _ => 1800 } })
}

// Only the Actors window owns this watcher. CLI scans, thumbnail reads and
// the game pipe stay offline. One download at a time, even on manual refresh.
pub fn watch(game: &Path, requests: Receiver<bool>, mut refresh: impl FnMut(Refresh) -> bool) {
    let mut loaded = None;
    let mut first = true;
    let mut job: Option<(String, std::thread::JoinHandle<bool>)> = None;
    let mut due = None;
    let mut round = 0u32;
    loop {
        let manual = if first { false } else {
            match requests.recv_timeout(Duration::from_secs(if job.is_some() { 1 } else { 10 })) {
                Ok(manual) => manual,
                Err(RecvTimeoutError::Disconnected) => break,
                Err(RecvTimeoutError::Timeout) => false,
            }
        };
        let stamp = latest_manifest(game);
        let changed = stamp != loaded;
        let mut completed = false;
        if job.as_ref().is_some_and(|(_, handle)| handle.is_finished()) {
            let (target, handle) = job.take().unwrap();
            let progressed = handle.join().unwrap_or(false);
            if stamp.as_ref() == Some(&target) {
                completed = progressed;
                due = Some(Instant::now() + retry_delay(round, progressed));
                round = if progressed { 0 } else { round.saturating_add(1) };
            }
        }
        let cause = if manual { Some(Refresh::Manual) }
            else if first { Some(Refresh::Startup) }
            else if changed { Some(Refresh::Manifest) }
            else if completed { Some(Refresh::Images) }
            else { None };
        first = false;
        if let Some(cause) = cause {
            let ok = refresh(cause);
            if stamp.is_none() {
                loaded = None;
                due = None;
                continue;
            }
            if !ok || latest_manifest(game) != stamp { continue; }
            if changed || manual {
                round = 0;
                due = Some(Instant::now());
            }
            loaded = stamp.clone();
        }
        if job.is_none() && due.is_some_and(|time| time <= Instant::now()) {
            due = None;
            let Some(target) = stamp else { continue };
            if !needs_prefetch(game) || manifest(game) != target { continue; }
            let root = game.to_owned();
            job = Some((target.clone(), std::thread::spawn(move || {
                super::legacy::icons::fetch_missing(&root, &target, round).is_ok()
            })));
        }
    }
}
fn load_cached(game:&Path)->Value {
    let base=path(game); let stamp=manifest(game);
    if let Some(v)=read(&base.join("desktop-catalog.json")) {
        if !stamp.is_empty() && v["manifest"]==stamp && v["catalog"]["bodies"].is_array() { return v["catalog"].clone(); }
    }
    if stamp.is_empty(){return Value::Null;}
    let Some(index)=read(&base.join("model-icons/index.json")) else {return Value::Null;};
    let mut bodies=Vec::new(); let mut heads=Vec::new(); let mut chars=BTreeSet::new();
    for record in index["records"].as_array().into_iter().flatten() {
        let Some(name)=record["name"].as_str() else {continue;};
        let (kind,id)=if let Some(id)=name.strip_prefix("img_cos_costume_head_").and_then(|s|s.strip_suffix("_head")){("heads",format!("costume_head_{id}"))}
          else if let Some(id)=name.strip_prefix("img_cos_").and_then(|s|s.strip_suffix("_body")){("bodies",id.to_owned())}else{continue;};
        let base_id=id.strip_prefix("costume_head_").unwrap_or(&id);let Some((character,_))=base_id.split_once('-') else {continue;};
        if character.is_empty() || !character.bytes().all(|c|c.is_ascii_lowercase()||c.is_ascii_digit()) {continue;}
        chars.insert(character.to_owned()); let row=json!({"id":id,"name":base_id,"character":character,"thumbnail":name,"provisional":true});
        if kind=="bodies" {bodies.push(row)}else{heads.push(row)}
    }
    bodies.sort_by(|a,b|a["id"].as_str().cmp(&b["id"].as_str()));heads.sort_by(|a,b|a["id"].as_str().cmp(&b["id"].as_str()));
    json!({"characters":chars.into_iter().map(|id|json!({"name":id,"id":id})).collect::<Vec<_>>(),"bodies":bodies,"heads":heads,"resources":[],"presets":[],"provisional":true})
}
/// Read installed Master translations for exact costume IDs and display names.
pub fn load(game: &Path) -> Value {
    let mut catalog = load_cached(game);
    let master = game.join("gakumas-local/local-files/masterTrans");
    let (Some(characters), Some(bodies), Some(heads)) = (
        read(&master.join("Character.json")),
        read(&master.join("Costume.json")),
        read(&master.join("CostumeHead.json")),
    ) else { return catalog; };

    let mut names = BTreeMap::new();
    for row in characters["data"].as_array().into_iter().flatten() {
        let Some(id) = row["id"].as_str() else { continue; };
        let name = format!("{}{}", row["lastName"].as_str().unwrap_or(""), row["firstName"].as_str().unwrap_or(""));
        if !id.is_empty() && !name.is_empty() { names.insert(id, name); }
    }
    if names.is_empty() { return catalog; }

    let mut parts = [Vec::new(), Vec::new()];
    for (kind, table) in [bodies, heads].iter().enumerate() {
        for row in table["data"].as_array().into_iter().flatten() {
            let Some(id) = row["id"].as_str() else { continue; };
            let costume = if kind == 0 { id } else {
                let Some(costume) = id.strip_prefix("costume_head_") else { continue; };
                costume
            };
            let Some((character, _)) = costume.split_once('-') else { continue; };
            if !names.contains_key(character) { continue; }
            let name = row["name"].as_str().filter(|name| !name.is_empty()).unwrap_or(id);
            let suffix = if kind == 0 { "body" } else { "head" };
            parts[kind].push(json!({"id":id,"name":name,"character":character,"thumbnail":format!("img_cos_{id}_{suffix}")}));
        }
    }
    if parts.iter().any(Vec::is_empty) { return catalog; }
    for (key, extra) in [("characters", names.into_iter().map(|(id,name)|json!({"id":id,"name":name})).collect()),
                             ("bodies", std::mem::take(&mut parts[0])), ("heads", std::mem::take(&mut parts[1]))] {
        let mut existing = catalog[key].as_array().cloned().unwrap_or_default();
        for row in extra {
            if let Some(old) = existing.iter_mut().find(|old| old["id"] == row["id"]) {
                if old["provisional"] == true || (key == "characters" && old["name"] == old["id"]) {
                    *old = row;
                }
            } else {
                existing.push(row);
            }
        }
        catalog[key] = existing.into();
    }
    catalog["provisional"] = false.into();
    catalog
}

pub fn refresh(game: &Path) -> Result<(Value, super::legacy::icons::Cache, String), String> {
    refresh_mode(game,false,&|_|{})
}
pub fn refresh_mode(game:&Path,full:bool,progress:&dyn Fn(String))->Result<(Value,super::legacy::icons::Cache,String),String>{
    use super::legacy::icons;
    let latest = latest_manifest(game).ok_or("找不到本地游戏资源清单。")?;
    let portraits=path(game).join("model-icons/portraits-v1.json");
    if full || manifest(game) != latest {
        progress("重读游戏资源清单并核验角色头像…".into());
        icons::build_index(game)?;
        if manifest(game) != latest {
            return Err("游戏资源清单正在变更，请更新完成后重新读取。".into());
        }
    } else if !portraits.is_file() && !needs_prefetch(game) {
        // One-time migration for existing offline costume caches.
        let _ = icons::build_index(game);
    }

    // Local bundles are sufficient. A cache miss must never delay the game pipe.
    let checked_sources = full || needs_prefetch(game);
    if checked_sources {
        progress("检查本地缩略图源文件，重建缺失图片…".into());
        let _ = icons::background_prefetch(game);
    }
    read_ready(game, &latest, full, progress, !checked_sources)
}

// A completed batch already tried local sources. Publish its available images
// without running the offline scanner again or overwriting the download report.
pub fn read_ready(game:&Path,latest:&str,full:bool,progress:&dyn Fn(String),repair:bool)->Result<(Value,super::legacy::icons::Cache,String),String>{
    use super::legacy::icons;
    let catalog = load(game);
    let count = |key| catalog[key].as_array().map_or(0, Vec::len);
    if count("bodies") == 0 || count("heads") == 0 {
        return Err("游戏安装目录中没有可用的身体和头部目录。".into());
    }
    let cache = icons::Cache::load(game);
    let (mut ready, total) = cache.check_pixels(full,progress)?;
    if repair && ready < total && manifest(game) == latest {
        // A stale success report must not suppress recovery of a broken image.
        let _ = icons::background_prefetch(game);
        ready = cache.check_pixels(false,progress)?.0;
    }
    if manifest(game) != latest {
        return Err("游戏资源清单正在变更，请更新完成后重新读取。".into());
    }
    let revision = latest.split(':').next().unwrap_or_default();
    let status = format!("已读取本地清单 {revision} · 身体 {} · 头部 {} · 缩略图 {ready}/{total}", count("bodies"), count("heads"));
    let status=if full {format!("头像 {} · 缩略图 {ready}/{total}",cache.portrait_count())}else{status};
    Ok((catalog, cache, status))
}

pub fn save(game:&Path,snapshot:&Value) {
    if snapshot["catalog_revision"].as_u64().unwrap_or(0)==0 || snapshot["bodies"].as_array().is_none_or(|a|a.is_empty()) {return;}
    let stamp=manifest(game); if stamp.is_empty(){return;}
    let mut c=json!({});for k in ["characters","bodies","heads","resources","models"] {c[k]=snapshot[k].clone();}
    c["presets"]=snapshot["presets"].as_array().map(|a|a.iter().filter(|p|p["builtin"]==true).cloned().collect::<Vec<_>>()).unwrap_or_default().into();
    let target=path(game).join("desktop-catalog.json");let tmp=target.with_extension("json.tmp");
    if let Ok(bytes)=serde_json::to_vec(&json!({"version":1,"manifest":stamp,"catalog":c})) {if std::fs::write(&tmp,bytes).is_ok(){let _=std::fs::rename(&tmp,&target).or_else(|_|{std::fs::copy(&tmp,&target).map(|_|())});let _=std::fs::remove_file(tmp);}}
}
pub fn merge(snapshot:&Value,catalog:&Value)->Value {
    let mut out=snapshot.clone(); if snapshot["catalog_revision"].as_u64().unwrap_or(0)>0 {return out;}
    if !catalog["characters"].is_array() { return with_preset_characters(out); }
    for k in ["characters","bodies","heads","resources","models"] {
        let mut merged=catalog[k].as_array().cloned().unwrap_or_default();
        for row in snapshot[k].as_array().into_iter().flatten() {if !merged.iter().any(|x|x["id"].is_string() && x["id"]==row["id"] || (k=="resources"||k=="models") && x==row){merged.push(row.clone());}}
        out[k]=merged.into();
    }
    let mut presets=catalog["presets"].as_array().cloned().unwrap_or_default();presets.extend(snapshot["presets"].as_array().into_iter().flatten().filter(|p|p["builtin"]!=true).cloned());out["presets"]=presets.into();
    out["offline_provisional"]=catalog["provisional"].clone();out["offline_catalog"]=true.into();with_preset_characters(out)
}
fn with_preset_characters(mut snapshot: Value) -> Value {
    let mut characters = snapshot["characters"].as_array().cloned().unwrap_or_default();
    for preset in snapshot["presets"].as_array().into_iter().flatten() {
        let Some(id) = preset["character"].as_str() else { continue; };
        if !characters.iter().any(|row| row["id"] == id) {
            characters.push(json!({"id":id,"name":id}));
        }
    }
    snapshot["characters"] = characters.into();
    snapshot
}
#[cfg(test)] mod tests {use super::*;#[test] fn preserves_user_presets_and_scene_status(){let live=json!({"catalog_revision":0,"admitted":false,"presets":[{"id":"mine","builtin":false}],"characters":[],"bodies":[],"heads":[],"resources":[]});let cached=json!({"characters":[{"id":"x"}],"bodies":[],"heads":[],"resources":[],"presets":[{"id":"base","builtin":true}]});let result=merge(&live,&cached);assert_eq!(result["presets"].as_array().unwrap().len(),2);assert_eq!(result["admitted"],false);assert_eq!(result["offline_catalog"],true);}}

#[cfg(test)] mod filesystem_tests {
    use super::*;
    #[test]
    fn window_detects_changes_and_preserves_manual_requests() {
        let root = std::env::temp_dir().join(format!("actors-watch-{}", std::process::id()));
        let file = root.join("octo/pdb/400/1/octocacheevai");
        std::fs::create_dir_all(file.parent().unwrap()).unwrap();
        let (tx, rx) = std::sync::mpsc::channel();
        // Drive ticks without sleeping. No index exists, so no downloader can run.
        for request in [false, false, true, false] { tx.send(request).unwrap(); }
        drop(tx);
        let mut seen = Vec::new();
        watch(&root, rx, |cause| {
            seen.push(cause);
            if cause == Refresh::Startup { std::fs::write(&file, b"one").unwrap(); }
            if cause == Refresh::Manual { std::fs::write(&file, b"two updated").unwrap(); }
            true
        });
        assert_eq!(seen, [Refresh::Startup, Refresh::Manifest, Refresh::Manual, Refresh::Manifest]);
        assert_eq!([0, 1, 2, 10].map(|n|retry_delay(n,false).as_secs()), [60, 300, 1800, 1800]);
        assert_eq!(retry_delay(5,true).as_secs(), 10);
        std::fs::remove_dir_all(root).unwrap();
    }
    #[test]
    fn reports_match_current_manifest_and_existing_files() {
        let root = std::env::temp_dir().join(format!("actors-icon-report-{}", std::process::id()));
        let file = root.join("octo/pdb/400/1/octocacheevai");
        std::fs::create_dir_all(file.parent().unwrap()).unwrap();
        std::fs::write(&file, b"test").unwrap();
        let stamp = latest_manifest(&root).unwrap();
        let base = path(&root).join("model-icons");
        std::fs::create_dir_all(base.join("png")).unwrap();
        let name = "img_cos_demo-cstm-0001_body";
        let digest = "0123456789abcdef0123456789abcdef";
        let index = json!({"manifest":stamp,"records":[{"name":name,"md5":digest}]});
        let report = json!({"manifest":stamp,"total":1,"ready":1,"failed":0});
        std::fs::write(base.join("index.json"),index.to_string()).unwrap();
        std::fs::write(base.join("prefetch-report.json"),report.to_string()).unwrap();
        assert!(needs_prefetch(&root));
        let key = format!("{digest}-d465ccb3dacb4e90"); // SHA-256 prefix of name
        for ext in ["png","json"] {
            std::fs::write(base.join("png").join(format!("{key}.{ext}")), b"present").unwrap();
        }
        assert!(!needs_prefetch(&root));
        std::fs::write(&file,b"changed").unwrap();
        assert!(needs_prefetch(&root));
        std::fs::remove_dir_all(root).unwrap();
    }
    #[test]
    fn reads_installed_costume_tables_without_a_game_catalog_cache() {
        let dir = std::env::temp_dir().join(format!("gakuactors-master-test-{}", std::process::id()));
        let master = dir.join("gakumas-local/local-files/masterTrans");
        std::fs::create_dir_all(&master).unwrap();
        let tables = [
            ("Character.json", json!({"id":"hski","lastName":"花海","firstName":"咲季"})),
            ("Costume.json", json!({"id":"hski-cstm-0000","name":"服装"})),
            ("CostumeHead.json", json!({"id":"costume_head_hski-cstm-0000","name":"发型"})),
        ];
        for (file, row) in &tables {
            std::fs::write(master.join(file), json!({"data":[row]}).to_string()).unwrap();
        }
        let catalog = load(&dir);
        assert_eq!(catalog["characters"][0]["name"], "花海咲季");
        assert_eq!(catalog["bodies"][0]["id"], "hski-cstm-0000");
        assert_eq!(catalog["heads"][0]["thumbnail"], "img_cos_costume_head_hski-cstm-0000_head");
        assert_eq!(catalog["provisional"], false);
        for (file, _) in tables { std::fs::remove_file(master.join(file)).unwrap(); }
        for subdir in ["gakumas-local/local-files/masterTrans", "gakumas-local/local-files", "gakumas-local", ""] {
            std::fs::remove_dir(dir.join(subdir)).unwrap();
        }
    }
    #[test] fn indexes_exact_icons_and_requires_current_manifest() {
        let dir=std::env::temp_dir().join(format!("gakuactors-catalog-test-{}",std::process::id()));
        let m=dir.join("octo/pdb/400/1/octocacheevai");std::fs::create_dir_all(m.parent().unwrap()).unwrap();std::fs::write(&m,b"manifest").unwrap();
        let meta=std::fs::metadata(&m).unwrap();let ns=meta.modified().unwrap().duration_since(std::time::UNIX_EPOCH).unwrap().as_nanos();
        let base=path(&dir).join("model-icons");std::fs::create_dir_all(&base).unwrap();
        let index=json!({"manifest":format!("1:{}:{ns}",meta.len()),"records":[{"name":"img_cos_hski-cstm-0000_body"},{"name":"img_cos_costume_head_hski-cstm-0000_head"},{"name":"irrelevant"}]});
        std::fs::write(base.join("index.json"),index.to_string()).unwrap();let c=load(&dir);
        assert_eq!(c["bodies"][0]["id"],"hski-cstm-0000");assert_eq!(c["heads"][0]["id"],"costume_head_hski-cstm-0000");assert_eq!(c["provisional"],true);
        std::fs::write(&m,b"updated manifest").unwrap();assert!(load(&dir).is_null());
        std::fs::remove_dir_all(dir).unwrap();
    }
}
