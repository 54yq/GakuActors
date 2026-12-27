use super::{model, s, strings, wardrobe, Entry, Image, Manager, Value};
use std::{
    cmp::Reverse,
    collections::HashMap,
    fs,
    path::{Path, PathBuf},
};

// Model tools and the resource catalog may need different Python versions.
pub(super) fn model_python(root: &Path) -> PathBuf {
    let runtime = root.join("runtime/python.exe");
    if runtime.is_file() {
        runtime
    } else {
        root.join("ResourceBackend/.venv/Scripts/python.exe")
    }
}

#[test]
fn model_tools_prefer_the_portable_runtime() {
    let dir = std::env::temp_dir().join(format!("actors-python-{}", std::process::id()));
    fs::create_dir(&dir).unwrap();
    let service = dir.join("ResourceBackend/.venv/Scripts/python.exe");
    let runtime = dir.join("runtime/python.exe");
    fs::create_dir_all(service.parent().unwrap()).unwrap();
    fs::write(&service, b"service").unwrap();
    assert_eq!(model_python(&dir), service);
    fs::create_dir(runtime.parent().unwrap()).unwrap();
    fs::write(&runtime, b"model").unwrap();
    assert_eq!(model_python(&dir), runtime);
    fs::remove_dir_all(dir).unwrap();
}

pub(super) fn folder() -> PathBuf {
    #[cfg(test)]
    if let Some(dir) = std::env::var_os("ACTORS_TEST_LIBRARY") {
        return dir.into();
    }
    std::env::current_exe().unwrap().parent().unwrap().join("External")
}

pub(super) fn picture(path: &str) -> Option<Image> {
    Image::load_from_path(Path::new(path)).ok()
}

pub(super) fn portrait(path: &str) -> Option<Image> {
    let src = image::open(path).ok()?;
    let w = src.width();
    let h = src.height();
    let size = (h * 38 / 100).max(1).min(w);
    let crop = src.crop_imm((w - size) / 2, 0, size, size).thumbnail(360, 360).to_rgba8();
    Some(Image::from_rgba8(
        slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(
            crop.as_raw(),
            crop.width(),
            crop.height(),
        ),
    ))
}

pub(super) fn chinese(name: &str) -> &str {
    match name {
        "渋谷凛" => "涩谷凛",
        "アナスタシア" => "安娜斯塔西娅",
        "八宮めぐる" => "八宫巡",
        "樋口円香" => "樋口圆香",
        "鈴木羽那" => "铃木羽那",
        "SCSP" => "闪耀色彩",
        "MLTD" => "百万现场",
        "CGSS" => "灰姑娘女孩",
        "UMA" => "赛马娘",
        "Humanoid" => "通用人形",
        _ => name,
    }
}

fn source_rank(work: &str, is_pmx: bool) -> u8 {
    if is_pmx {
        return 4;
    }
    match work {
        "闪耀色彩" => 0,
        "百万现场" => 1,
        "灰姑娘女孩" => 2,
        "赛马娘" => 3,
        _ => 5,
    }
}

fn attachment_preview(item: &mut Entry) {
    if !item.wings && !item.stand {
        return;
    }
    let mask = u8::from(item.wings && item.wings_on) + 2 * u8::from(item.stand && item.stand_on);
    let card = folder().join("Previews").join(format!("{}_parts{mask}.png", item.key));
    if let Ok(image) = Image::load_from_path(&card) {
        item.body = image;
    }
}

fn outfit_catalog() -> Value {
    let Ok(path) = fs::read_to_string(folder().parent().unwrap().join("Import/outfit-provider.txt")) else {
        return Value::Null;
    };
    let dir = Path::new(path.trim()).join("data/catalogs");
    let active = fs::read_to_string(dir.join("active-models.txt")).unwrap_or_default();
    if !active.trim().bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-') {
        return Value::Null;
    }
    let path = dir.join(active.trim()).join("scsp-outfits.json");
    if !path.metadata().is_ok_and(|m| m.len() < 4 * 1024 * 1024) {
        return Value::Null;
    }
    fs::read(path)
        .ok()
        .and_then(|data| serde_json::from_slice(&data).ok())
        .unwrap_or_default()
}

fn outfit_hint(item: &mut Entry, v: &Value, sets: &Value, records: &[Record]) {
    if s(v, "game") != "SCSP" {
        return;
    }
    let dress = s(&v["outfit"], "dress");
    let key = if dress.is_empty() {
        let k = s(v, "jobKey");
        if k.is_empty() {
            item.key.to_string()
        } else {
            k.to_string()
        }
    } else {
        format!("scsp_{}", dress.rsplit('/').next().unwrap_or("").trim_end_matches(".prefab"))
    };
    let Some(plan) = sets[&key]["plan"].as_array() else {
        return;
    };
    if plan.is_empty() {
        return;
    }
    let matches = |row: &Value| {
        row["outfit"]
            .as_object()
            .is_some_and(|parts| parts.len() == plan.len() && plan.iter().all(|id| parts.values().any(|x| x == id)))
    };
    if matches(v) {
        if let Some(rec) = records.iter().find(|r| {
            matches(&r.value)
                && r.value["outfitRevision"].is_string()
                && r.value["outfitRevision"] == sets[&key]["revision"]
                && r.value["outfitRevision"] != v["outfitRevision"]
                && Path::new(s(&r.value, "source")).is_file()
        }) {
            item.set_card = rec.key.as_str().into();
            item.set_message = "已有更新版套装，原卡已保留".into();
        }
        return;
    }
    if let Some(rec) = records
        .iter()
        .find(|r| matches(&r.value) && Path::new(s(&r.value, "source")).is_file())
    {
        item.set_card = rec.key.as_str().into();
        item.set_message = "原套装已入库，当前搭配已保留".into();
    } else {
        item.set_code = key.into();
        let mut names = vec![];
        for id in plan {
            if v["outfit"].as_object().is_some_and(|p| p.values().any(|x| x == id)) {
                continue;
            }
            let part = id.as_str().unwrap_or("");
            if part.contains("/m_hair_") {
                names.push("发型");
            }
            if part.contains("/m_acce_") && !names.contains(&"配饰") {
                names.push("配饰");
            }
        }
        item.set_message = if names.is_empty() {
            "有可用的原套装".into()
        } else {
            format!("可补全配套{}，保留当前搭配", names.join("、")).into()
        };
    }
}

#[derive(Clone)]
struct Record {
    key: String,
    is_pmx: bool,
    work: String,
    folder_group: String,
    person_name: String,
    value: Value,
}

// Older whole-model imports may only carry the exporter key or raw costume code.
fn dress_code<'a>(key: &'a str, v: &'a Value) -> Option<&'a str> {
    if s(v, "game") != "SCSP" || s(v, "name").is_empty() {
        return None;
    }
    let dress = s(&v["outfit"], "dress").rsplit('/').next()?;
    let code = if !dress.is_empty() {
        dress.strip_prefix("m_dress_")?.strip_suffix(".prefab")?
    } else {
        s(v, "jobKey")
            .strip_prefix("scsp_m_dress_")
            .or_else(|| key.strip_prefix("scsp_m_dress_"))
            .unwrap_or(s(v, "costume"))
    };
    let mut fields = code.split('_');
    let (id, style, color) = (fields.next()?, fields.next()?, fields.next()?);
    (fields.next().is_none()
        && id.len() == 4
        && id.bytes().all(|b| b.is_ascii_digit())
        && !style.is_empty()
        && style.bytes().all(|b| b.is_ascii_alphanumeric())
        && color.len() == 2
        && color.bytes().all(|b| b.is_ascii_digit()))
    .then_some(code)
}

fn consolidate(records: Vec<Record>, sets: &Value, select: &str) -> Vec<Record> {
    let mut index: HashMap<(String, String), usize> = HashMap::new();
    let mut result: Vec<Record> = vec![];
    for row in records {
        if row.is_pmx {
            result.push(row);
            continue;
        }
        let Some(code) = dress_code(&row.key, &row.value) else {
            result.push(row);
            continue;
        };
        let group = (row.person_name.clone(), code.to_owned());
        let i = *index.entry(group).or_insert(result.len());
        if i == result.len() {
            result.push(row);
            continue;
        }
        let entry = &sets[format!("scsp_m_dress_{code}")];
        let plan = entry["plan"].as_array();
        let revision = entry["revision"].as_str();
        let rank = |r: &Record| {
            let v = &r.value;
            let parts = v["outfit"].as_object();
            let official = parts.zip(plan).is_some_and(|(p, a)| {
                !a.is_empty() && p.len() == a.len() && a.iter().all(|id| p.values().any(|x| x == id))
            });
            let rev_match = official
                && revision.is_some_and(|rev| !rev.is_empty() && v["outfitRevision"].as_str() == Some(rev));
            (
                Path::new(s(v, "source")).is_file(),
                r.key == select,
                rev_match,
                official,
                !s(&v["outfit"], "hair").is_empty(),
                parts.map_or(0, |p| p.len()),
            )
        };
        if rank(&row) > rank(&result[i]) {
            result[i] = row;
        }
    }
    result
}

struct PersonGroup {
    key: String,
    name: String,
    work: String,
    is_pmx: bool,
    is_scsp: bool,
    cards: Vec<Record>,
}

fn person_key(is_pmx: bool, work: &str, name: &str) -> String {
    format!("{}:{}:{}", if is_pmx { "pmx" } else { "fbx" }, work, name)
}

fn card_title_and_subtitle(rec: &Record) -> (String, String) {
    let v = &rec.value;
    let source = Path::new(s(v, "source"));
    if rec.is_pmx {
        let stem = source
            .file_stem()
            .and_then(|x| x.to_str())
            .filter(|x| !x.is_empty())
            .unwrap_or(&rec.person_name);
        let folder = source
            .parent()
            .and_then(Path::file_name)
            .and_then(|p| p.to_str())
            .unwrap_or("PMX");
        return (stem.to_owned(), format!("PMX · {folder}"));
    }
    if v["outfit"].is_object() {
        let described = wardrobe::describe(&v["outfit"]);
        let mut parts = described.split(" · ");
        let first = parts.next().unwrap_or("");
        let rest: Vec<_> = parts.collect();
        let title = if let Some(code) = dress_code(&rec.key, v) {
            let short = code.split('_').next().unwrap_or(code);
            format!("服装 {short}")
        } else if !first.is_empty() {
            first.to_owned()
        } else {
            s(v, "costume").to_owned()
        };
        let subtitle = if !rest.is_empty() {
            rest.join(" · ")
        } else {
            "标准套装".to_owned()
        };
        return (title, subtitle);
    }
    if let Some(code) = dress_code(&rec.key, v) {
        let short = code.split('_').next().unwrap_or(code);
        return (format!("服装 {short}"), format!("整模 · {code}"));
    }
    let costume = s(v, "costume").trim();
    let title = if !costume.is_empty() {
        costume.to_owned()
    } else {
        rec.person_name.clone()
    };
    (title, format!("{} · FBX 整模", rec.work))
}

fn build_card_entry(rec: &Record, sets: &Value, outfits: &[Record]) -> Entry {
    let v = &rec.value;
    let source = Path::new(s(v, "source"));
    let full = picture(s(v, "full"));
    let head = if s(v, "portrait") == s(v, "full") || s(v, "portrait").is_empty() {
        portrait(s(v, "full"))
    } else {
        picture(s(v, "portrait"))
    };
    let (title, subtitle) = card_title_and_subtitle(rec);
    let can_wardrobe = !rec.is_pmx && v["outfit"].is_object();
    let can_tryon = !rec.is_pmx;
    let mut item = Entry {
        wings: rec.is_pmx && source.with_extension("wings.pmxpart").is_file(),
        stand: rec.is_pmx && source.with_extension("stand.pmxpart").is_file(),
        wings_on: rec.is_pmx && !folder().join(format!("{}.wings-off", rec.key)).exists(),
        stand_on: rec.is_pmx && folder().join(format!("{}.stand-on", rec.key)).exists(),
        is_pmx: rec.is_pmx,
        can_wardrobe,
        can_tryon,
        key: rec.key.as_str().into(),
        label: title.into(),
        tags: rec.work.as_str().into(),
        detail: subtitle.into(),
        avatar: format!(
            "{}{} · {} 组网格 · {} 个骨骼\n{}",
            if !s(v, "costume").is_empty() {
                format!("{}\n", s(v, "costume"))
            } else {
                String::new()
            },
            if rec.is_pmx { "PMX" } else { "FBX" },
            v["meshCount"].as_u64().map_or("—".into(), |n| n.to_string()),
            v["bindCount"].as_u64().map_or("—".into(), |n| n.to_string()),
            source.display()
        )
        .into(),
        head_ready: head.is_some() || full.is_some(),
        head: head.clone().or(full.clone()).unwrap_or_default(),
        body: full.or(head).unwrap_or_default(),
        body_ready: source.is_file(),
        ..Default::default()
    };
    attachment_preview(&mut item);
    outfit_hint(&mut item, v, sets, outfits);
    item
}

fn read_all_records() -> Vec<Record> {
    let mut paths: Vec<_> = folder()
        .read_dir()
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e == "json"))
        .collect();
    paths.sort();
    let mut records = vec![];
    for path in paths {
        if !path.metadata().is_ok_and(|m| m.len() <= 65536) {
            continue;
        }
        let Ok(data) = fs::read(&path) else {
            continue;
        };
        let Ok(v) = serde_json::from_slice::<Value>(&data) else {
            continue;
        };
        if v["wardrobeRuntime"] == true {
            continue;
        }
        let key = path.file_stem().unwrap().to_string_lossy().into_owned();
        if key.is_empty()
            || !key.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
            || key.len() > 64
        {
            continue;
        }
        let source = Path::new(s(&v, "source"));
        let is_pmx = source.extension().is_some_and(|x| x.eq_ignore_ascii_case("pmx"));
        let is_fbx = source.extension().is_some_and(|x| x.eq_ignore_ascii_case("fbx"));
        if !is_pmx && !is_fbx {
            continue;
        }
        let work = if is_pmx {
            "PMX".to_owned()
        } else {
            let g = chinese(s(&v, "game")).trim();
            if g.is_empty() {
                "FBX".to_owned()
            } else {
                g.to_owned()
            }
        };
        let folder_group = if is_pmx {
            source.parent().unwrap_or(source).display().to_string()
        } else {
            work.clone()
        };
        let raw_name = chinese(s(&v, "name")).trim();
        let person_name = if !raw_name.is_empty() {
            raw_name.to_owned()
        } else {
            source
                .file_stem()
                .and_then(|x| x.to_str())
                .filter(|x| !x.is_empty())
                .unwrap_or(&key)
                .to_owned()
        };
        records.push(Record {
            key,
            is_pmx,
            work,
            folder_group,
            person_name,
            value: v,
        });
    }
    records
}

fn group_people(records: Vec<Record>) -> Vec<PersonGroup> {
    let mut index: HashMap<String, usize> = HashMap::new();
    let mut groups: Vec<PersonGroup> = vec![];
    for rec in records {
        let pkey = person_key(rec.is_pmx, &rec.work, &rec.person_name);
        if let Some(&i) = index.get(&pkey) {
            groups[i].cards.push(rec);
        } else {
            let is_scsp = !rec.is_pmx && s(&rec.value, "game") == "SCSP";
            let i = groups.len();
            index.insert(pkey.clone(), i);
            groups.push(PersonGroup {
                key: pkey,
                name: rec.person_name.clone(),
                work: rec.work.clone(),
                is_pmx: rec.is_pmx,
                is_scsp,
                cards: vec![rec],
            });
        }
    }
    for group in &mut groups {
        group.cards.sort_by(|a, b| {
            let a_modular = a.value["outfit"].is_object();
            let b_modular = b.value["outfit"].is_object();
            b_modular
                .cmp(&a_modular)
                .then_with(|| s(&a.value, "costume").cmp(s(&b.value, "costume")))
                .then_with(|| a.key.cmp(&b.key))
        });
    }
    groups.sort_by(|a, b| {
        source_rank(&a.work, a.is_pmx)
            .cmp(&source_rank(&b.work, b.is_pmx))
            .then_with(|| Reverse(a.cards.len()).cmp(&Reverse(b.cards.len())))
            .then_with(|| a.name.cmp(&b.name))
    });
    groups
}

pub fn load(ui: &Manager, select: &str) {
    let source_filter = ui.get_ext_source().clamp(0, 2);
    let all_records = read_all_records();
    let outfits: Vec<Record> = all_records
        .iter()
        .filter(|r| !r.is_pmx && r.value["outfit"].is_object())
        .cloned()
        .collect();
    let sets = if source_filter == 2 {
        Value::Null
    } else {
        outfit_catalog()
    };

    // Filter by source tab (0=all, 1=FBX, 2=PMX)
    let records: Vec<Record> = all_records
        .into_iter()
        .filter(|r| match source_filter {
            1 => !r.is_pmx,
            2 => r.is_pmx,
            _ => true,
        })
        .collect();

    // Build group filter list
    let mut groups: Vec<String> = match source_filter {
        2 => vec!["全部目录".into()],
        1 => ["全部作品", "闪耀色彩", "百万现场", "灰姑娘女孩", "赛马娘"]
            .map(String::from)
            .to_vec(),
        _ => ["全部来源", "闪耀色彩", "百万现场", "灰姑娘女孩", "赛马娘", "PMX"]
            .map(String::from)
            .to_vec(),
    };
    for rec in &records {
        let g = if source_filter == 2 {
            &rec.folder_group
        } else {
            &rec.work
        };
        if !groups.contains(g) {
            groups.push(g.clone());
        }
    }
    let mut group = ui.get_ext_group().max(0) as usize;
    if group >= groups.len() || !select.is_empty() {
        group = 0;
    }
    ui.set_ext_groups(strings(groups.clone()));
    ui.set_ext_group(group as i32);

    // Count total people in current source before group/search filter
    let consolidated_all = consolidate(records, &sets, select);
    let total_people_count = group_people(consolidated_all.clone()).len();
    ui.set_ext_people_total(total_people_count as i32);

    // Apply group filter and search query
    let q = ui.get_ext_query().trim().to_lowercase();
    let filtered: Vec<Record> = consolidated_all
        .into_iter()
        .filter(|r| {
            let group_val = if source_filter == 2 {
                &r.folder_group
            } else {
                &r.work
            };
            let group_ok = group == 0 || group_val == &groups[group];
            let text_ok = q.is_empty()
                || [
                    r.person_name.as_str(),
                    s(&r.value, "name"),
                    s(&r.value, "costume"),
                    s(&r.value, "game"),
                    r.work.as_str(),
                    r.folder_group.as_str(),
                    r.key.as_str(),
                ]
                .iter()
                .any(|x| x.to_lowercase().contains(&q));
            group_ok && text_ok
        })
        .collect();

    let people = group_people(filtered);
    let wanted_person = ui.get_ext_person_key();
    let (person_idx, card_idx) = if !select.is_empty() {
        people
            .iter()
            .enumerate()
            .find_map(|(pi, p)| p.cards.iter().position(|c| c.key == select).map(|ci| (pi, ci)))
            .unwrap_or((0, 0))
    } else if let Some(pi) = people.iter().position(|p| p.key == wanted_person.as_str()) {
        let ci = (ui.get_ext_index().max(0) as usize).min(people[pi].cards.len().saturating_sub(1));
        (pi, ci)
    } else {
        (0, 0)
    };

    let people_entries: Vec<Entry> = people
        .iter()
        .enumerate()
        .map(|(i, p)| {
            let avatar_rec = p
                .cards
                .iter()
                .find(|c| !s(&c.value, "portrait").is_empty() || !s(&c.value, "full").is_empty())
                .or_else(|| p.cards.first());
            let head = avatar_rec.and_then(|r| {
                let v = &r.value;
                if s(v, "portrait") == s(v, "full") || s(v, "portrait").is_empty() {
                    portrait(s(v, "full")).or_else(|| picture(s(v, "full")))
                } else {
                    picture(s(v, "portrait")).or_else(|| picture(s(v, "full")))
                }
            });
            Entry {
                key: p.key.as_str().into(),
                label: p.name.as_str().into(),
                tags: p.work.as_str().into(),
                detail: format!("{} · {} 套", p.work, p.cards.len()).into(),
                body_count: p.cards.len() as i32,
                is_pmx: p.is_pmx,
                can_wardrobe: p.is_scsp,
                can_tryon: !p.is_pmx,
                selected: i == person_idx,
                head_ready: head.is_some(),
                head: head.unwrap_or_default(),
                ..Default::default()
            }
        })
        .collect();

    ui.set_ext_people(model(people_entries));
    if let Some(person) = people.get(person_idx) {
        ui.set_ext_person_index(person_idx as i32);
        ui.set_ext_person_key(person.key.as_str().into());
        ui.set_ext_person_name(person.name.as_str().into());
        ui.set_ext_person_source(person.work.as_str().into());
        ui.set_ext_person_scsp(person.is_scsp);
        ui.set_pmx_view(person.is_pmx);

        let entries: Vec<Entry> = person
            .cards
            .iter()
            .enumerate()
            .map(|(i, rec)| {
                let mut e = build_card_entry(rec, &sets, &outfits);
                e.selected = i == card_idx;
                e
            })
            .collect();
        ui.set_ext_total(entries.len() as i32);
        ui.set_ext_start(0);
        ui.set_ext_index(card_idx as i32);
        ui.set_external_models(model(entries));
    } else {
        ui.set_ext_person_index(-1);
        ui.set_ext_person_key("".into());
        ui.set_ext_person_name("".into());
        ui.set_ext_person_source("".into());
        ui.set_ext_person_scsp(false);
        ui.set_pmx_view(source_filter == 2);
        ui.set_ext_total(0);
        ui.set_ext_start(0);
        ui.set_ext_index(0);
        ui.set_external_models(model(vec![]));
    }
    ui.set_ext_face(false);
    ui.set_ext_more(false);
}

pub fn toggle_attachment(ui: &Manager, key: &str, wings: bool) {
    use slint::Model;
    let rows = ui.get_external_models();
    let index = ui.get_ext_index() as usize;
    let Some(mut item) = rows.row_data(index) else {
        return;
    };
    if item.key.as_str() != key || !(if wings { item.wings } else { item.stand }) {
        return;
    }
    let (suffix, create) = if wings {
        ("wings-off", item.wings_on)
    } else {
        ("stand-on", !item.stand_on)
    };
    let path = folder().join(format!("{key}.{suffix}"));
    let result = if create {
        fs::File::create_new(path).map(|_| ())
    } else {
        fs::remove_file(path)
    };
    if let Err(err) = result {
        ui.set_ext_feedback(format!("附件设置保存失败，请刷新后重试（{err}）").into());
        return;
    }
    if wings {
        item.wings_on = !create;
    } else {
        item.stand_on = create;
    }
    attachment_preview(&mut item);
    rows.set_row_data(index, item);
    ui.set_ext_face(false);
    ui.set_ext_more(false);
    ui.set_ext_feedback("已保存，场景中使用此模型的人物同步切换附件".into());
}

pub fn import(ui: &Manager) {
    import_kind(ui, ui.get_ext_source() == 2 || ui.get_pmx_view());
}

pub fn import_kind(ui: &Manager, pmx: bool) {
    use slint::ComponentHandle;
    if ui.get_ext_busy() {
        return;
    }
    let title = if pmx {
        "选择 PMX 模型文件夹（包含子目录）"
    } else {
        "选择 FBX 模型文件夹（包含子目录）"
    };
    let path = match super::music_window::platform::choose_folder(ui.window(), title) {
        Ok(Some(path)) => path,
        Ok(None) => return,
        Err(e) => {
            ui.set_ext_feedback(e.into());
            return;
        }
    };
    let mut command = std::process::Command::new(folder().with_file_name("GakuActors.Convert.exe"));
    command
        .arg(if pmx { "--pmx-library" } else { "--library" })
        .arg(folder())
        .arg(path);
    run_import(ui, command, pmx);
}

pub(super) fn run_import(ui: &Manager, mut command: std::process::Command, pmx: bool) {
    use slint::ComponentHandle;
    let sync = command.get_args().any(|arg| arg == "--sync-outfits");
    ui.set_ext_busy(true);
    ui.set_ext_feedback("".into());
    ui.set_import_failed(false);
    ui.set_import_seconds(0);
    ui.set_import_title(if sync { "检查闪耀色彩套装" } else { "正在导入模型" }.into());
    ui.set_import_detail("扫描文件夹…".into());
    ui.set_import_fraction(0.02);
    let weak = ui.as_weak();
    std::thread::spawn(move || {
        use std::io::{BufRead, BufReader};
        use std::os::windows::process::CommandExt;
        use std::process::Stdio;
        let output = command
            .env("GAKUACTORS_IMPORT_PROGRESS", "1")
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .creation_flags(0x08000000)
            .spawn();
        let (mut good, mut bad, mut last, mut why) = (0, 0, String::new(), String::new());
        match output {
            Ok(mut child) => {
                let (mut index, mut total) = (1u64, 1u64);
                for line in BufReader::new(child.stdout.take().unwrap()).lines() {
                    let Ok(line) = line else { break };
                    let Ok(row) = serde_json::from_str::<Value>(&line) else {
                        continue;
                    };
                    if let Some(stage) = row["progress"].as_str() {
                        total = row["total"].as_u64().unwrap_or(total).max(1);
                        index = row["index"].as_u64().unwrap_or(index).clamp(1, total);
                        let title = if sync {
                            "检查并补全部件".to_string()
                        } else {
                            format!("导入 {}　{index} / {total}", if pmx { "PMX" } else { "FBX" })
                        };
                        let detail = stage.to_owned();
                        let fraction = import_fraction(index, total, row["step"].as_u64().unwrap_or(0));
                        let _ = weak.upgrade_in_event_loop(move |ui| {
                            ui.set_import_title(title.into());
                            ui.set_import_detail(detail.into());
                            ui.set_import_fraction(fraction);
                        });
                        continue;
                    }
                    if sync && row["summary"].is_string() {
                        why = s(&row, "summary").to_owned();
                        good = 1;
                        bad = row["failed"].as_u64().unwrap_or(0);
                    } else if let Some(part) = row["part"].as_str() {
                        good += 1;
                        why = format!("{part}已入库，可在「换衣间」中选择");
                    } else if let Some(id) = row["id"].as_str() {
                        last = id.into();
                        good += 1;
                        if row["outfit"].is_object() {
                            why = "配套部件已入库，可在换衣间自定义搭配".into();
                        }
                        if row["materialWarnings"].is_array() {
                            why = "部分材质需确认，已保留默认渲染".into();
                        }
                    } else {
                        bad += 1;
                        why = s(&row, "error").to_owned();
                    }
                }
                let ok = child.wait().is_ok_and(|status| status.success());
                if good + bad == 0 || (!ok && bad == 0) || good + bad < total {
                    why = "转换器未返回完整结果，请检查模型文件".into();
                    bad += total.saturating_sub(good + bad).max(1);
                }
            }
            Err(e) => {
                bad = 1;
                why = e.to_string();
            }
        }
        let _ = weak.upgrade_in_event_loop(move |ui| {
            ui.set_ext_busy(false);
            ui.set_import_failed(bad > 0);
            ui.set_import_fraction(1.);
            if sync {
                ui.set_import_title(
                    if bad == 0 {
                        "套装检查完成"
                    } else {
                        "套装检查有未完成项"
                    }
                    .into(),
                );
                ui.set_import_detail(why.clone().into());
                load(&ui, "");
                ui.set_ext_feedback(why.into());
                return;
            }
            ui.set_import_title(
                (if bad == 0 {
                    "模型导入完成"
                } else if good == 0 {
                    "模型导入失败"
                } else {
                    "部分模型导入失败"
                })
                .into(),
            );
            ui.set_import_detail(format!("通过 {good} 个，失败 {bad} 个　{why}").into());
            if !last.is_empty() {
                let target_source = if pmx { 2 } else { 1 };
                if ui.get_ext_source() != 0 && ui.get_ext_source() != target_source {
                    ui.set_ext_source(0);
                }
                ui.set_ext_query("".into());
                load(&ui, &last);
            }
            ui.set_ext_feedback(
                format!("{} 检查通过 {good} 个，失败 {bad} 个　{why}", if pmx { "PMX" } else { "FBX" }).into(),
            );
        });
    });
}

fn import_fraction(index: u64, total: u64, step: u64) -> f32 {
    let total = total.max(1);
    let done = (index.clamp(1, total) - 1) as f32 + step.min(100) as f32 / 100.;
    0.02 + 0.96 * done / total as f32
}

#[test]
fn batch_progress_reserves_completion_for_exit() {
    assert_eq!(import_fraction(1, 2, 100), import_fraction(2, 2, 0));
    assert!(import_fraction(2, 2, 99) < 1.);
    assert!(import_fraction(0, 0, 0).is_finite());
}

// Only move the card manifest. External models, previews, source bundles and
// attachment settings can be shared, and are never deletion targets.
struct Card {
    key: String,
    pmx: bool,
    bytes: Vec<u8>,
    path: PathBuf,
}

impl Card {
    fn read(dir: &Path, key: &str, pmx: bool) -> std::io::Result<Self> {
        use std::io::{Error, ErrorKind::InvalidData};
        let invalid = || Error::new(InvalidData, "卡片已变化，请刷新后重试");
        if key.is_empty() || key.len() > 64 || !key.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-') {
            return Err(invalid());
        }
        let path = dir.join(format!("{key}.json"));
        let meta = fs::symlink_metadata(&path)?;
        if !meta.is_file() || meta.len() > 65536 {
            return Err(invalid());
        }
        let bytes = fs::read(&path)?;
        let data: Value = serde_json::from_slice(&bytes).map_err(|_| invalid())?;
        if !Path::new(s(&data, "source"))
            .extension()
            .is_some_and(|x| x.eq_ignore_ascii_case(if pmx { "pmx" } else { "fbx" }))
        {
            return Err(invalid());
        }
        Ok(Self {
            key: key.into(),
            pmx,
            bytes,
            path,
        })
    }

    fn move_to(&mut self, target: PathBuf) -> std::io::Result<()> {
        use std::os::windows::ffi::OsStrExt;
        if fs::read(&self.path)? != self.bytes {
            return Err(std::io::Error::other("卡片已变化，请刷新后重试"));
        }
        let wide = |p: &Path| p.as_os_str().encode_wide().chain(Some(0)).collect::<Vec<_>>();
        // MoveFileW never replaces an existing destination, including a re-import.
        #[link(name = "kernel32")]
        extern "system" {
            fn MoveFileW(from: *const u16, to: *const u16) -> i32;
        }
        let (from, to) = (wide(&self.path), wide(&target));
        if unsafe { MoveFileW(from.as_ptr(), to.as_ptr()) } == 0 {
            return Err(std::io::Error::last_os_error());
        }
        self.path = target;
        Ok(())
    }

    fn archive(&mut self, dir: &Path) -> std::io::Result<()> {
        let trash = dir.join("Removed");
        fs::create_dir_all(&trash)?;
        if trash.canonicalize()?.parent() != Some(dir.canonicalize()?.as_path()) {
            return Err(std::io::Error::other("卡片回收目录无效"));
        }
        let stamp = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_nanos();
        self.move_to(trash.join(format!("{}-{stamp}.json", self.key)))
    }

    fn restore(&mut self, dir: &Path) -> std::io::Result<()> {
        self.move_to(dir.join(format!("{}.json", self.key)))
    }
}

#[derive(Default)]
pub(super) struct CardHistory {
    pending: Option<Card>,
    removed: Vec<Card>,
}

impl CardHistory {
    pub(super) fn action(&mut self, ui: &Manager, action: &str) {
        use slint::Model;
        if action == "card-cancel" {
            self.pending = None;
            ui.set_card_confirm(false);
            return;
        }
        if ui.get_ext_busy() {
            return;
        }
        let dir = folder();
        let selected = ui.get_external_models().row_data(ui.get_ext_index() as usize);
        match action {
            "card-delete" => {
                let Some(row) = selected else { return };
                match Card::read(&dir, row.key.as_str(), row.is_pmx) {
                    Ok(card) => {
                        ui.set_pmx_view(card.pmx);
                        self.pending = Some(card);
                        ui.set_card_confirm(true);
                    }
                    Err(e) => ui.set_ext_feedback(format!("无法删除：{e}").into()),
                }
            }
            "card-confirm" => {
                ui.set_card_confirm(false);
                let Some(mut card) = self.pending.take() else {
                    return;
                };
                if !selected.is_some_and(|row| row.key.as_str() == card.key && row.is_pmx == card.pmx) {
                    return;
                }
                if let Err(e) = card.archive(&dir) {
                    ui.set_ext_feedback(format!("删除失败：{e}").into());
                    return;
                }
                self.removed.push(card);
                load(ui, "");
                ui.set_ext_feedback("卡片已移至回收目录，模型文件已保留".into());
            }
            "card-undo" => {
                let Some(card) = self.removed.last_mut() else {
                    return;
                };
                if let Err(e) = card.restore(&dir) {
                    ui.set_ext_feedback(format!("恢复失败，未覆盖已有卡片：{e}").into());
                    return;
                }
                let target_source = if card.pmx { 2 } else { 1 };
                if ui.get_ext_source() != 0 && ui.get_ext_source() != target_source {
                    ui.set_ext_source(0);
                }
                ui.set_ext_query("".into());
                load(ui, &card.key);
                self.removed.pop();
                ui.set_ext_feedback("已恢复外部角色卡".into());
            }
            _ => return,
        }
        ui.set_card_undo(!self.removed.is_empty());
    }
}

#[test]
fn card_archive_preserves_sources_and_rejects_conflicts() {
    let dir = std::env::temp_dir().join(format!("actors-delete-{}", std::process::id()));
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir(&dir).unwrap();
    assert!(Card::read(&dir, "../bad", false).is_err());
    for ext in ["fbx", "pmx"] {
        let path = dir.join("test.json");
        let data = format!(r#"{{"source":"asset.{ext}"}}"#);
        let source = dir.join(format!("asset.{ext}"));
        fs::write(&source, b"source").unwrap();
        fs::write(&path, &data).unwrap();
        let mut card = Card::read(&dir, "test", ext == "pmx").unwrap();
        fs::write(&path, b"changed").unwrap();
        assert!(card.archive(&dir).is_err());
        fs::write(&path, &data).unwrap();
        card.archive(&dir).unwrap();
        assert!(!path.exists());
        assert_eq!(fs::read(&source).unwrap(), b"source");
        fs::write(&path, b"new card").unwrap();
        assert!(card.restore(&dir).is_err());
        assert_eq!(fs::read(&path).unwrap(), b"new card");
        fs::remove_file(&path).unwrap();
        card.restore(&dir).unwrap();
        assert_eq!(fs::read_to_string(&path).unwrap(), data);
    }
    fs::remove_dir_all(dir).unwrap();
}

#[test]
fn groups_external_cards_by_person_and_merges_fbx_and_pmx() {
    let records = vec![
        Record {
            key: "a1".into(),
            is_pmx: false,
            work: "闪耀色彩".into(),
            folder_group: "闪耀色彩".into(),
            person_name: "樋口圆香".into(),
            value: serde_json::json!({"game":"SCSP","name":"樋口円香","costume":"0024","outfit":{"dress":"d1"}}),
        },
        Record {
            key: "a2".into(),
            is_pmx: false,
            work: "闪耀色彩".into(),
            folder_group: "闪耀色彩".into(),
            person_name: "樋口圆香".into(),
            value: serde_json::json!({"game":"SCSP","name":"樋口円香","costume":"2826","outfit":{"dress":"d2"}}),
        },
        Record {
            key: "p1".into(),
            is_pmx: true,
            work: "PMX".into(),
            folder_group: "Si".into(),
            person_name: "Si".into(),
            value: serde_json::json!({"game":"PMX","name":"Si","source":"C:/m/Si/祀.pmx"}),
        },
        Record {
            key: "p2".into(),
            is_pmx: true,
            work: "PMX".into(),
            folder_group: "Si".into(),
            person_name: "Si".into(),
            value: serde_json::json!({"game":"PMX","name":"Si","source":"C:/m/Si/祀精简.pmx"}),
        },
    ];
    let people = group_people(records);
    assert_eq!(people.len(), 2);
    assert_eq!(people[0].name, "樋口圆香");
    assert_eq!(people[0].cards.len(), 2);
    assert!(people[0].is_scsp);
    assert_eq!(people[1].name, "Si");
    assert_eq!(people[1].cards.len(), 2);
    assert!(people[1].is_pmx);
}

#[test]
fn consolidate_prefers_matching_outfit_revision_over_stale_card() {
    let dir = std::env::temp_dir().join(format!("actors-rev-{}", std::process::id()));
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir(&dir).unwrap();
    let fbx = dir.join("SCSP.fbx");
    fs::write(&fbx, b"fbx").unwrap();
    let parts = serde_json::json!({"head":"h","hair":"r","dress":"root/m_dress_2600_14nofa_00.prefab"});
    let sets = serde_json::json!({
        "scsp_m_dress_2600_14nofa_00": {
            "plan": ["h", "r", "root/m_dress_2600_14nofa_00.prefab"],
            "revision": "rev_new_123"
        }
    });
    let records = vec![
        Record {
            key: "scsp_m_dress_2600_14nofa_00".into(),
            is_pmx: false,
            work: "闪耀色彩".into(),
            folder_group: "闪耀色彩".into(),
            person_name: "大崎甘奈".into(),
            value: serde_json::json!({"game":"SCSP","name":"大崎甘奈","source":fbx,"outfit":parts}),
        },
        Record {
            key: "scsp_rev_new".into(),
            is_pmx: false,
            work: "闪耀色彩".into(),
            folder_group: "闪耀色彩".into(),
            person_name: "大崎甘奈".into(),
            value: serde_json::json!({"game":"SCSP","name":"大崎甘奈","source":fbx,"outfit":parts,"outfitRevision":"rev_new_123"}),
        },
    ];
    let merged = consolidate(records, &sets, "");
    assert_eq!(merged.len(), 1);
    assert_eq!(merged[0].key, "scsp_rev_new");
    fs::remove_dir_all(dir).unwrap();
}
