//! Shared selection for the dressing-room viewport, spawn and restore actions.
use super::{external, legacy, rows, s, strings, wardrobe, Manager};
use serde_json::{json, Value};
use slint::Model;
use std::{fs, os::windows::process::CommandExt, process::Command};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum OpenMode {
    Auto,
    External,
    Native,
    NativeFromCard,
}

pub fn cards() -> Vec<Value> {
    let dir = external::folder();
    let root = dir.parent().unwrap();
    let fit = root.join("ModelPreview/GakuActors.Fit.exe");
    let tool = if fit.is_file() {
        fit
    } else {
        root.join("GakuActors.Convert.exe")
    };
    let Ok(result) = Command::new(tool)
        .arg("--outfit-index")
        .arg(dir)
        .creation_flags(0x08000000)
        .output()
    else {
        return vec![];
    };
    if !result.status.success() {
        return vec![];
    }
    serde_json::from_slice(&result.stdout).unwrap_or_default()
}

pub fn manifests() -> Vec<Value> {
    let mut cards = vec![];
    for entry in external::folder().read_dir().into_iter().flatten().flatten() {
        let path = entry.path();
        if !path.extension().is_some_and(|x| x == "json") || !path.metadata().is_ok_and(|m| m.len() <= 65536) {
            continue;
        }
        let id = path.file_stem().unwrap().to_string_lossy();
        if id.is_empty() || id.len() > 64 || !id.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-') {
            continue;
        }
        let Some(v) = fs::read(&path).ok().and_then(|b| serde_json::from_slice::<Value>(&b).ok()) else {
            continue;
        };
        let src = std::path::Path::new(s(&v, "source"));
        if !src.is_absolute()
            || s(&v, "source").starts_with('\\')
            || !src
                .extension()
                .is_some_and(|x| x.eq_ignore_ascii_case("fbx") || x.eq_ignore_ascii_case("pmx"))
            || !src.is_file()
        {
            continue;
        }
        cards.push(json!({
            "id": id,
            "game": v["game"],
            "name": v["name"],
            "costume": v["costume"],
            "outfit": v["outfit"],
            "runtime": v["wardrobeRuntime"]
        }));
    }
    cards
}

pub fn fit_async(ui: &Manager) {
    use slint::ComponentHandle;
    let ticket = ui.get_wardrobe_session().wrapping_add(1);
    ui.set_wardrobe_session(ticket);
    ui.set_fitting_parts(true);
    let weak = ui.as_weak();
    std::thread::spawn(move || {
        static CACHE: std::sync::Mutex<Option<(Vec<(std::path::PathBuf, u64, std::time::SystemTime)>, Vec<Value>)>> =
            std::sync::Mutex::new(None);
        let mut cache = CACHE.lock().unwrap_or_else(|e| e.into_inner());
        let dir = external::folder();
        let mut paths = vec![
            dir.parent().unwrap().join("ExternalReference.json"),
            dir.parent().unwrap().join("ModelPreview/GakuActors.Fit.exe"),
        ];
        for c in manifests() {
            let path = dir.join(format!("{}.json", s(&c, "id")));
            if let Some(v) = fs::read(&path).ok().and_then(|b| serde_json::from_slice::<Value>(&b).ok()) {
                let src = std::path::PathBuf::from(s(&v, "source"));
                paths.extend([src.with_extension("live"), src.with_extension("hair"), src, path]);
            }
        }
        paths.sort();
        let stamp = paths
            .into_iter()
            .filter_map(|p| {
                let m = p.metadata().ok()?;
                Some((p, m.len(), m.modified().ok()?))
            })
            .collect::<Vec<_>>();
        let fitted = if let Some((_, v)) = cache.as_ref().filter(|(k, _)| *k == stamp) {
            v.clone()
        } else {
            let v = cards();
            if !v.is_empty() {
                *cache = Some((stamp, v.clone()));
            }
            v
        };
        drop(cache);
        let _ = weak.upgrade_in_event_loop(move |ui| {
            if ui.get_wardrobe_session() != ticket || !ui.get_outfit_open() {
                return;
            }
            ui.set_fitting_parts(false);
            let d = data(&ui);
            let mut all = rows(&d, "cards");
            for card in &mut all {
                if let Some(f) = fitted.iter().find(|f| f["id"] == card["id"]) {
                    for k in ["canHair", "canFace", "mask"] {
                        card[k] = f[k].clone();
                    }
                }
            }
            let prev_donor = ui.get_mix_donor();
            let current_wear_source = ui.get_wear_source().to_string();
            let target_key = if ui.get_wear_mode() {
                if prev_donor > 0 && !current_wear_source.is_empty() {
                    current_wear_source
                } else {
                    s(&d, "donor_target").to_owned()
                }
            } else {
                s(&d, "selected").to_owned()
            };
            capabilities(&ui, &all, &target_key);
            if ui.get_wear_mode() && ui.get_mix_donor() != prev_donor {
                saved(&ui);
                ui.invoke_action("inline-refresh".into(), "".into());
            }
        });
    });
}

fn data(ui: &Manager) -> Value {
    serde_json::from_str(ui.get_mix_data().as_str()).unwrap_or(Value::Null)
}

fn active_base_index(ui: &Manager, d: &Value) -> Option<usize> {
    if ui.get_mix_full() {
        return d["full_index"].as_u64().map(|v| v as usize);
    }
    let idx = ui.get_mix_base();
    if idx < 0 {
        return None;
    }
    if let Some(visible) = d["visible"].as_array() {
        return visible.get(idx as usize).and_then(Value::as_u64).map(|v| v as usize);
    }
    let total = d["bases"].as_array().map_or(0, Vec::len);
    ((idx as usize) < total).then_some(idx as usize)
}

fn current_base<'a>(ui: &Manager, d: &'a Value) -> &'a Value {
    active_base_index(ui, d)
        .and_then(|i| d["bases"].get(i))
        .unwrap_or(&Value::Null)
}

fn sync_visible_bases(ui: &Manager, d: &mut Value, native: bool) -> Vec<usize> {
    let bases = rows(d, "bases");
    let visible: Vec<usize> = bases
        .iter()
        .enumerate()
        .filter(|(_, b)| !b["full"].is_array() && b["looks"].is_array() == native)
        .map(|(i, _)| i)
        .collect();
    d["visible"] = json!(visible);
    ui.set_mix_bases(strings(
        visible.iter().map(|&i| s(&bases[i], "label").to_owned()).collect(),
    ));
    ui.set_base_tags(strings(
        visible
            .iter()
            .map(|&i| {
                if bases[i]["looks"].is_array() {
                    "原生".into()
                } else {
                    "SCSP".into()
                }
            })
            .collect(),
    ));
    visible
}

fn catalog(snapshot: &Value, people: &[Value], cards: &[Value], source: &str) -> Vec<Value> {
    let mut bases = vec![];
    let mut chars = rows(snapshot, "characters");
    let presets = rows(snapshot, "presets");
    let heads = rows(snapshot, "heads");
    let bodies = rows(snapshot, "bodies");
    for p in &presets {
        if !chars.iter().any(|c| c["id"] == p["character"]) {
            chars.push(json!({
                "id": p["character"],
                "name": s(p, "name").split('·').next().unwrap_or("").trim()
            }));
        }
    }
    for c in chars {
        let id = s(&c, "id");
        if id.is_empty() {
            continue;
        }
        let mut looks: Vec<_> = presets
            .iter()
            .filter(|p| p["character"] == id && s(p, "factory").is_empty())
            .cloned()
            .collect();
        let mut outfits: Vec<_> = bodies.iter().filter(|p| p["character"] == id).cloned().collect();
        outfits.sort_by_key(|p| !s(p, "id").ends_with("-cstm-0000"));
        if let Some(default) = outfits.first() {
            for head in heads.iter().filter(|h| h["character"] == id) {
                looks.push(json!({
                    "id": "catalog-outfit",
                    "name": head["name"],
                    "head": head["id"],
                    "character": id,
                    "body": default["id"],
                    "headPermille": 1000
                }));
            }
        }
        if !looks.is_empty() {
            bases.push(json!({
                "key": format!("native:{id}"),
                "label": s(&c, "name"),
                "looks": looks,
                "bodies": outfits
            }));
        }
    }
    for (i, p) in people.iter().enumerate() {
        bases.push(json!({
            "key": format!("parts:{}", s(p, "actor")),
            "label": external::chinese(s(p, "name")),
            "person": i
        }));
    }
    // Keep the source card available for preview and legacy looks only.
    // A non-editable card must never add a second person to the picker.
    for card in cards {
        if card["runtime"] == true || card["id"] != source {
            continue;
        }
        if people
            .iter()
            .any(|p| rows(p, "presets").iter().any(|item| item["id"] == card["id"] || item["parts"] == card["outfit"]))
        {
            continue;
        }
        let key = format!("model:{}:{}", s(card, "game"), s(card, "name"));
        bases.push(json!({
            "key": key,
            "label": external::chinese(s(card, "name")),
            "full": [card]
        }));
        break;
    }
    bases
}

fn label(card: &Value) -> String {
    let costume = s(card, "costume");
    if costume.is_empty() {
        s(card, "id").into()
    } else {
        costume.into()
    }
}

pub fn capabilities(ui: &Manager, cards: &[Value], key: &str) {
    let donors: Vec<_> = cards
        .iter()
        .filter(|c| c["runtime"] != true && c["mask"].as_u64().unwrap_or(0) > 0)
        .cloned()
        .collect();
    let choices = |slot: &str| {
        cards
            .iter()
            .filter(|c| c["runtime"] != true && c[slot] == true)
            .cloned()
            .collect::<Vec<_>>()
    };
    let faces = choices("canFace");
    let hairs = choices("canHair");
    let labels = |items: &[Value], slot: &str| {
        strings(
            std::iter::once(if slot == "hair" {
                "原生发型".into()
            } else {
                "原生脸型".into()
            })
            .chain(items.iter().map(|c| {
                let source = s(&c["outfit"], slot);
                let code = source.rsplit('/').next().unwrap_or("").trim_end_matches(".prefab");
                format!(
                    "{} · {} · {}",
                    external::chinese(s(c, "name")),
                    code,
                    label(c).split(" · ").next().unwrap_or("")
                )
            }))
            .collect(),
        )
    };
    ui.set_mix_faces(labels(&faces, "head"));
    ui.set_mix_hairs(labels(&hairs, "hair"));
    ui.set_mix_donors(strings(
        std::iter::once("保留原生造型".into())
            .chain(donors.iter().map(|d| {
                format!(
                    "{} · {}",
                    external::chinese(s(d, "name")),
                    if d["outfit"]["dress"].is_string() {
                        wardrobe::describe(&d["outfit"])
                    } else {
                        label(d)
                    }
                )
            }))
            .collect(),
    ));
    ui.set_mix_donor(donors.iter().position(|c| c["id"] == key).map_or(0, |i| i as i32 + 1));
    let mut d = data(ui);
    d["faces"] = json!(faces);
    d["hairs"] = json!(hairs);
    d["donors"] = json!(donors);
    d["cards"] = json!(cards);
    ui.set_mix_data(d.to_string().into());
    if ui.get_wear_mode() {
        donor(ui);
    }
}

fn scoped(people: &[Value], i: usize, selected: &Value, cross: bool) -> Value {
    let mut person = people[i].clone();
    let presets = rows(&person, "presets");
    let anchor = presets
        .iter()
        .find(|p| p["id"] == *selected)
        .or_else(|| presets.iter().find(|p| p["official"] == true))
        .or(presets.first());
    let mut slots = rows(&person, "slots");
    if cross {
        for other in people {
            if other["actor"] == person["actor"] {
                continue;
            }
            for slot in rows(other, "slots") {
                let dest = if let Some(j) = slots.iter().position(|v| v["key"] == slot["key"]) {
                    j
                } else {
                    slots.push(json!({"key": slot["key"], "name": slot["name"], "choices": []}));
                    slots.len() - 1
                };
                let choices = slots[dest]["choices"].as_array_mut().unwrap();
                for mut c in rows(&slot, "choices") {
                    if choices.iter().any(|v| v["id"] == c["id"]) {
                        continue;
                    }
                    if !s(&c, "id").is_empty() {
                        c["sourceName"] = json!(external::chinese(s(other, "name")));
                    }
                    choices.push(c);
                }
            }
        }
    } else if let Some(anchor) = anchor {
        let allowed: Vec<_> = presets
            .iter()
            .filter(|p| p["parts"]["dress"] == anchor["parts"]["dress"])
            .collect();
        for slot in &mut slots {
            let key = s(slot, "key").to_owned();
            slot["choices"] = json!(rows(slot, "choices")
                .iter()
                .filter(|c| s(c, "id").is_empty() || allowed.iter().any(|p| p["parts"][&key] == c["id"]))
                .collect::<Vec<_>>());
        }
        slots.retain(|slot| rows(slot, "choices").iter().any(|c| !s(c, "id").is_empty()));
        person["presets"] = json!(allowed);
    }
    person["slots"] = json!(slots);
    person
}

fn apply_scope(ui: &Manager, d: &Value, i: usize, keep: Option<Value>) {
    let mut people = rows(d, "people");
    if i >= people.len() {
        return;
    }
    let person = scoped(&people, i, &d["selected"], ui.get_cross_parts());
    let presets = rows(&person, "presets");
    let n = presets
        .iter()
        .position(|p| p["id"] == d["selected"])
        .or_else(|| presets.iter().position(|p| p["official"] == true))
        .map_or(usize::from(!presets.is_empty()), |x| x + 1);
    people[i] = person.clone();
    ui.set_outfit_data(json!(people).to_string().into());
    wardrobe::select(ui, &person, n);
    if let Some(req) = keep {
        for (j, slot) in rows(&person, "slots").iter().enumerate() {
            let id = s(&req["parts"], s(slot, "key"));
            if let Some(k) = rows(slot, "choices").iter().position(|c| c["id"] == id) {
                wardrobe::action(ui, "outfit-pick", &format!("{j}:{k}"));
            }
        }
    }
}

pub fn change_scope(ui: &Manager) {
    let d = data(ui);
    let keep = if ui.get_cross_parts() { request(ui) } else { None };
    apply_scope(ui, &d, ui.get_outfit_person() as usize, keep);
}

#[cfg(test)]
pub fn init(ui: &Manager, people: Vec<Value>, cards: Vec<Value>, key: &str) {
    init_mode(ui, people, cards, key, OpenMode::Auto);
}

pub fn init_mode(ui: &Manager, people: Vec<Value>, cards: Vec<Value>, key: &str, mode: OpenMode) {
    ui.set_saved_actor(0);
    let snapshot = data(ui);
    let native_char = s(&snapshot, "native_char").to_owned();
    let native_preset = s(&snapshot, "native_preset").to_owned();
    let bases = catalog(&snapshot, &people, &cards, key);
    let resolved_key = cards
        .iter()
        .find(|c| c["id"] == key && c["outfit"]["dress"].is_string())
        .and_then(|c| {
            people
                .iter()
                .flat_map(|p| p["presets"].as_array().into_iter().flatten())
                .find(|p| p["parts"] == c["outfit"])
        })
        .map_or(key, |p| s(p, "id"))
        .to_owned();

    let full_index = bases.iter().position(|b| b["full"].is_array());
    let has_native = bases.iter().any(|b| b["looks"].is_array());
    let has_external = bases.iter().any(|b| !b["looks"].is_array());

    let want_native = match mode {
        OpenMode::Native | OpenMode::NativeFromCard => has_native,
        OpenMode::External => !has_external && has_native,
        OpenMode::Auto => {
            if let Some(i) = bases.iter().position(|b| {
                if let Some(p) = b["person"].as_u64() {
                    rows(&people[p as usize], "presets").iter().any(|item| item["id"] == resolved_key)
                } else {
                    rows(b, "full").iter().any(|item| item["id"] == resolved_key)
                }
            }) {
                bases[i]["looks"].is_array()
            } else {
                has_native
            }
        }
    };

    let donor_target = match mode {
        OpenMode::NativeFromCard => key.to_owned(),
        OpenMode::Native => String::new(),
        OpenMode::External | OpenMode::Auto => {
            if want_native {
                String::new()
            } else {
                resolved_key.to_owned()
            }
        }
    };

    let mut d = json!({
        "bases": bases,
        "people": people,
        "selected": resolved_key,
        "source_card": key,
        "donor_target": donor_target,
        "native_char": native_char,
        "native_preset": native_preset,
        "full_index": full_index
    });

    ui.set_cross_parts(false);
    let visible = sync_visible_bases(ui, &mut d, want_native);
    ui.set_mix_data(d.to_string().into());
    wardrobe::show(ui, people);

    let use_full = !want_native
        && full_index.is_some_and(|fi| rows(&d["bases"][fi], "full").iter().any(|c| c["id"] == resolved_key));

    ui.set_wear_mode(want_native);
    ui.set_mix_full(use_full);
    ui.set_mix_pick_native(mode == OpenMode::NativeFromCard);

    if want_native {
        let preferred_vis = if !native_char.is_empty() {
            visible
                .iter()
                .position(|&bi| s(&d["bases"][bi], "key") == format!("native:{native_char}"))
                .unwrap_or(0)
        } else {
            0
        };
        ui.set_mix_base(preferred_vis as i32);
    } else if !use_full {
        let preferred_vis = visible
            .iter()
            .position(|&bi| {
                d["bases"][bi]["person"].as_u64().is_some_and(|p| {
                    rows(&d["people"][p as usize], "presets")
                        .iter()
                        .any(|item| item["id"] == resolved_key)
                })
            })
            .unwrap_or(0);
        ui.set_mix_base(preferred_vis as i32);
    } else {
        ui.set_mix_base(0);
    }

    capabilities(ui, &cards, &donor_target);
    select_base(ui);

    // When entering Native mode from Page 0, pre-select the active preset on that character.
    if want_native && !native_preset.is_empty() {
        let d_now = data(ui);
        let b = current_base(ui, &d_now);
        if let Some(hi) = rows(b, "looks").iter().position(|p| s(p, "id") == native_preset) {
            ui.set_mix_head(hi as i32);
            select_head(ui);
            saved(ui);
        }
    }

    ui.set_closet_tab(0);
}

pub fn select_base(ui: &Manager) {
    let d = data(ui);
    let b = current_base(ui, &d);
    if !b.is_object() {
        ui.set_source_name("".into());
        ui.set_mix_status("".into());
        ui.set_orbit_status("".into());
        saved(ui);
        return;
    }
    let is_native = b["looks"].is_array();
    let is_full = b["full"].is_array();
    ui.set_wear_mode(is_native);
    ui.set_mix_full(is_full);
    ui.set_source_name(s(b, "label").into());
    ui.set_mix_status("".into());
    ui.set_orbit_status("".into());
    if is_native {
        ui.set_mix_heads(strings(
            rows(b, "looks").iter().map(|p| s(p, "name").into()).collect(),
        ));
        ui.set_mix_head(0);
        ui.set_mix_face(0);
        ui.set_mix_hair(0);
        select_head(ui);
        ui.set_mix_bodies(strings(
            std::iter::once("随头部预设".into())
                .chain(rows(b, "bodies").iter().map(|p| s(p, "name").into()))
                .collect(),
        ));
        ui.set_mix_body(0);
        donor(ui);
    } else if is_full {
        let cards = rows(b, "full");
        ui.set_mix_heads(strings(cards.iter().map(label).collect()));
        ui.set_mix_head(
            cards
                .iter()
                .position(|c| c["id"] == d["selected"])
                .unwrap_or(0) as i32,
        );
    } else if let Some(i) = b["person"].as_u64() {
        ui.set_outfit_person(i as i32);
        apply_scope(ui, &d, i as usize, None);
    }
    ui.set_closet_tab(0);
    saved(ui);
}

pub fn select_head(ui: &Manager) {
    let d = data(ui);
    let b = current_base(ui, &d);
    let p = &b["looks"][ui.get_mix_head() as usize];
    ui.set_mix_size(p["headPermille"].as_i64().unwrap_or(1000).clamp(750, 1300) as i32);
    ui.set_mix_body(0);
}

pub fn donor(ui: &Manager) {
    let d = data(ui);
    let idx = ui.get_mix_donor();
    let card = if idx > 0 {
        d["donors"].get((idx - 1) as usize).unwrap_or(&Value::Null)
    } else {
        &Value::Null
    };
    let bits = card["mask"].as_u64().unwrap_or_default();
    ui.set_wear_source(s(card, "id").into());
    ui.set_mix_can_body(bits & 16 != 0);
    ui.set_mix_replace(bits & 16 != 0);
    ui.set_has_headwear(bits & 1 != 0);
    ui.set_wear_head(bits & 1 != 0);
    ui.set_has_glasses(bits & 2 != 0);
    ui.set_wear_eyes(bits & 2 != 0);
    ui.set_has_earring(bits & 4 != 0);
    ui.set_wear_ear(bits & 4 != 0);
    ui.set_has_facewear(bits & 8 != 0);
    ui.set_wear_face(bits & 8 != 0);
    accessory_rows(ui, &d, &std::array::from_fn(|_| s(card, "id").to_owned()));
}

pub fn mask(ui: &Manager) -> u8 {
    wardrobe::wear_mask(ui)
        | (if ui.get_mix_replace() && ui.get_mix_can_body() { 16 } else { 0 })
        | (if ui.get_mix_face() > 0 { 64 } else { 0 })
        | (if ui.get_mix_hair() > 0 { 128 } else { 0 })
}

pub fn request(ui: &Manager) -> Option<Value> {
    let d = data(ui);
    let b = current_base(ui, &d);
    let h = ui.get_mix_head().max(0) as usize;
    if ui.get_wear_mode() {
        let mut preset = b["looks"].get(h)?.clone();
        if ui.get_mix_body() > 0 && !s(&preset, "head").is_empty() {
            preset["body"] = b["bodies"].get(ui.get_mix_body() as usize - 1)?["id"].clone();
            preset["id"] = json!("catalog-outfit");
        }
        preset["headPermille"] = json!(ui.get_mix_size());
        let face = if ui.get_mix_face() > 0 {
            s(&d["faces"][(ui.get_mix_face() - 1) as usize], "id")
        } else {
            ""
        };
        let hair = if ui.get_mix_hair() > 0 {
            s(&d["hairs"][(ui.get_mix_hair() - 1) as usize], "id")
        } else {
            ""
        };
        let donor = ui.get_wear_source();
        let ids = slot_ids(ui, &d);
        let card = if mask(ui) & 16 != 0 {
            donor.as_str()
        } else if let Some(first) = ids.iter().find(|id| !id.is_empty()) {
            first.as_str()
        } else if !face.is_empty() {
            face
        } else {
            hair
        };
        return Some(json!({
            "native": preset,
            "game": legacy::music::game_root().ok()?,
            "mask": mask(ui),
            "card": card,
            "accessory_cards": ids,
            "face_card": face,
            "hair_card": hair,
            "donor": donor.as_str()
        }));
    }
    if ui.get_mix_full() {
        return Some(json!({"whole": true, "mask": 32, "card": b["full"].get(h)?["id"]}));
    }
    let people = serde_json::from_str::<Vec<Value>>(ui.get_outfit_data().as_str()).ok()?;
    wardrobe::request(ui, people.get(ui.get_outfit_person() as usize)?)
}

pub fn spawn(ui: &Manager, instance: &Value, carrier: &str) -> Option<Value> {
    let req = request(ui)?;
    if let Some(p) = req.get("native") {
        return Some(json!({
            "action": "spawn_outfit",
            "preset_id": p["id"],
            "head": p["head"],
            "body": p["body"],
            "face_card": req["face_card"],
            "hair_card": req["hair_card"],
            "headPermille": p["headPermille"],
            "instance": instance,
            "accessory_cards": req["accessory_cards"],
            "wear_mask": req["mask"],
            "external_id": if mask(ui) > 0 { s(&req, "card") } else { "" }
        }));
    }
    let d = data(ui);
    let card = if req["whole"] == true {
        s(&req, "card")
    } else {
        s(d["cards"].as_array()?.iter().find(|c| c["outfit"] == req["parts"])?, "id")
    };
    if carrier.is_empty() || card.is_empty() {
        return None;
    }
    Some(json!({
        "action": "spawn_external",
        "preset_id": carrier,
        "instance": instance,
        "external_id": card
    }))
}

fn file() -> std::path::PathBuf {
    external::folder().parent().unwrap().join("WardrobeLooks.json")
}

fn slot_ids(ui: &Manager, d: &Value) -> [String; 4] {
    std::array::from_fn(|i| {
        if wardrobe::wear_mask(ui) & (1 << i) == 0 {
            return String::new();
        }
        let index = ui.get_accessory_slots().row_data(i).map_or(0, |slot| slot.picked);
        if index == 0 {
            return ui.get_wear_source().to_string();
        }
        d["donors"]
            .as_array()
            .into_iter()
            .flatten()
            .filter(|c| c["mask"].as_u64().unwrap_or(0) & (1 << i) != 0)
            .nth((index - 1) as usize)
            .map(|v| s(v, "id").to_owned())
            .unwrap_or_default()
    })
}

fn accessory_rows(ui: &Manager, d: &Value, ids: &[String; 4]) {
    let donors = rows(d, "donors");
    let mut flags = 0;
    let slots = ["帽子 / 发饰", "眼镜", "耳饰", "面饰"]
        .iter()
        .enumerate()
        .map(|(i, title)| {
            let mut names = vec!["不佩戴".to_owned()];
            let mut picked = 0;
            for card in donors.iter().filter(|c| c["mask"].as_u64().unwrap_or(0) & (1 << i) != 0) {
                if card["id"] == ids[i] {
                    picked = names.len() as i32;
                    flags |= 1 << i;
                }
                let key = ["headwear", "glasses", "earring", "acce9"][i];
                let part = s(&card["outfit"], key)
                    .rsplit('/')
                    .next()
                    .unwrap_or("")
                    .trim_end_matches(".prefab")
                    .trim_start_matches("m_acce_");
                let costume = label(card);
                let set = costume.split(" · ").next().unwrap_or("");
                let name = if part.is_empty() {
                    format!("{} · {}", external::chinese(s(card, "name")), set)
                } else {
                    format!("{} · {} · 套装 {}", external::chinese(s(card, "name")), part, set)
                };
                names.push(if names.contains(&name) {
                    format!("{name} · {}", s(card, "id"))
                } else {
                    name
                });
            }
            if names.len() == 1 {
                names[0] = "暂无可拆分配件".into();
            }
            super::OutfitSlot {
                title: (*title).into(),
                choices: strings(names),
                tags: Default::default(),
                picked,
                accessory: true,
            }
        })
        .collect();
    ui.set_accessory_slots(super::model(slots));
    ui.set_wear_head(flags & 1 != 0);
    ui.set_wear_eyes(flags & 2 != 0);
    ui.set_wear_ear(flags & 4 != 0);
    ui.set_wear_face(flags & 8 != 0);
}

pub fn pick_accessory(ui: &Manager, arg: &str) {
    let slots = ui.get_accessory_slots();
    if arg == "clear" {
        accessory_rows(ui, &data(ui), &Default::default());
        return;
    }
    let Some((i, n)) = arg.split_once(':') else { return };
    let (Ok(i), Ok(n)) = (i.parse::<usize>(), n.parse::<usize>()) else {
        return;
    };
    if let Some(mut slot) = slots.row_data(i) {
        if n >= slot.choices.row_count() {
            return;
        }
        slot.picked = n as i32;
        slots.set_row_data(i, slot);
        match i {
            0 => ui.set_wear_head(n != 0),
            1 => ui.set_wear_eyes(n != 0),
            2 => ui.set_wear_ear(n != 0),
            3 => ui.set_wear_face(n != 0),
            _ => {}
        }
    }
}

pub fn switch_kind(ui: &Manager, native: bool) {
    switch_kind_with_donor(ui, native, None);
}

pub fn tryon_native(ui: &Manager) {
    let d = data(ui);
    let card_id = request(ui)
        .and_then(|r| r["card"].as_str().map(str::to_owned))
        .filter(|id| !id.is_empty())
        .unwrap_or_else(|| s(&d, "source_card").to_owned());
    switch_kind_with_donor(ui, true, Some(&card_id));
}

fn switch_kind_with_donor(ui: &Manager, native: bool, donor_card: Option<&str>) {
    let mut d = data(ui);
    let visible = sync_visible_bases(ui, &mut d, native);
    if visible.is_empty() {
        ui.set_mix_status(
            if native {
                "暂无可用的原生人物目录，请先读取游戏人物目录"
            } else {
                "暂无可分件换装的外部人物"
            }
            .into(),
        );
        return;
    }
    let target_donor = donor_card.map(str::to_owned).unwrap_or_default();
    if native {
        d["donor_target"] = json!(target_donor);
    }
    let preferred_vis = if native {
        let nc = s(&d, "native_char");
        if !nc.is_empty() {
            visible
                .iter()
                .position(|&bi| s(&d["bases"][bi], "key") == format!("native:{nc}"))
                .unwrap_or(0)
        } else {
            0
        }
    } else {
        0
    };
    let donors = rows(&d, "donors");
    let donor_idx = if native && !target_donor.is_empty() {
        donors
            .iter()
            .position(|c| c["id"] == target_donor)
            .map_or(0, |i| i as i32 + 1)
    } else {
        0
    };
    ui.set_mix_data(d.to_string().into());
    ui.set_mix_full(false);
    ui.set_wear_mode(native);
    ui.set_mix_pick_native(native && donor_card.is_some());
    ui.set_mix_base(preferred_vis as i32);
    ui.set_mix_donor(donor_idx);
    select_base(ui);
    if native {
        let np = s(&d, "native_preset");
        if !np.is_empty() {
            let b = current_base(ui, &d);
            if let Some(hi) = rows(b, "looks").iter().position(|p| s(p, "id") == np) {
                ui.set_mix_head(hi as i32);
                select_head(ui);
                saved(ui);
            }
        }
    }
}

// Serialize the whole read/modify/rename across the regular and Lab desktops.
fn edit_lock() -> Result<fs::File, String> {
    let lock = fs::OpenOptions::new().write(true).create(true).truncate(false)
        .open(file().with_extension("json.lock")).map_err(|e| e.to_string())?;
    lock.try_lock().map_err(|_| "另一窗口正在修改预设，请稍后重试".to_owned())?;
    Ok(lock)
}

fn read_items() -> Result<Vec<Value>, String> {
    let path = file();
    if !path.try_exists().map_err(|e| e.to_string())? {
        return Ok(vec![]);
    }
    serde_json::from_slice(&fs::read(path).map_err(|e| e.to_string())?).map_err(|e| e.to_string())
}

fn write_items(items: &[Value]) -> Result<(), String> {
    let path = file();
    let tmp = path.with_extension(format!("{}.tmp", std::process::id()));
    fs::write(&tmp, serde_json::to_vec_pretty(items).unwrap()).map_err(|e| e.to_string())?;
    fs::rename(tmp, path).map_err(|e| e.to_string())
}

pub fn saved(ui: &Manager) {
    let d = data(ui);
    let old: Vec<String> = serde_json::from_str(ui.get_saved_keys().as_str()).unwrap_or_default();
    let selected = old.get(ui.get_saved_actor() as usize);
    let mut items = read_items().unwrap_or_else(|e| {
        ui.set_mix_status(format!("无法读取预设：{e}").into());
        Vec::new()
    });
    let mut keys = vec![String::new()];
    let mut labels = vec!["全部角色".to_owned()];
    let bases = rows(&d, "bases");
    for item in &items {
        let key = s(&item["look"], "base");
        if keys.iter().any(|k| k == key) { continue; }
        let label = bases.iter().find(|b| b["key"] == key)
            .map(|b| s(b, "label")).filter(|v| !v.is_empty()).unwrap_or(key);
        labels.push(if key.starts_with("native:") { label.to_owned() } else { format!("[外部] {label}") });
        keys.push(key.to_owned());
    }
    let index = keys.iter().position(|k| Some(k) == selected).unwrap_or(0);
    if index > 0 {
        items.retain(|v| v["look"]["base"] == keys[index]);
    }
    ui.set_saved_keys(json!(keys).to_string().into());
    ui.set_saved_actors(strings(labels));
    ui.set_saved_actor(index as i32);
    ui.set_saved_data(json!(items).to_string().into());
    ui.set_mix_saved(strings(
        std::iter::once("我的预设".into())
            .chain(items.iter().map(|v| s(v, "name").into()))
            .collect(),
    ));
    ui.set_mix_saved_index(0);
    ui.set_delete_index(0);
}

fn selected_item(ui: &Manager, idx: i32) -> Result<Value, String> {
    let item = serde_json::from_str::<Value>(ui.get_saved_data().as_str()).unwrap_or_default();
    let v = &item[idx.saturating_sub(1) as usize];
    if !v["look"]["base"].is_string() {
        return Err("请选择有效预设".into());
    }
    Ok(v.clone())
}

pub fn delete(ui: &Manager) -> Result<(), String> {
    let item = selected_item(ui, ui.get_delete_index())?;
    let _lock = edit_lock()?;
    let mut items = read_items()?;
    let i = items.iter().position(|v| v == &item).ok_or("预设已变化，请重新选择")?;
    items.remove(i);
    write_items(&items)?;
    saved(ui);
    Ok(())
}

pub fn save(ui: &Manager) -> Result<(), String> {
    let d = data(ui);
    let req = request(ui).ok_or("请选择完整搭配")?;
    let base = current_base(ui, &d);
    let _lock = edit_lock()?;
    let mut items = read_items()?;
    let mut look = json!({
        "base": base["key"],
        "card": req.get("donor").unwrap_or(&req["card"]),
        "face_card": req["face_card"],
        "hair_card": req["hair_card"],
        "size": req["native"]["headPermille"],
        "parts": req["parts"],
        "mask": req["mask"],
        "preset": req["native"]["id"],
        "head": req["native"]["head"],
        "body": req["native"]["body"]
    });
    if s(&req["native"], "body").is_empty() && !s(&req["native"], "bodyAsset").is_empty() {
        look["bodyAsset"] = req["native"]["bodyAsset"].clone();
    }
    if req["cross"] == true {
        look["cross"] = json!(true);
    }
    if req["accessory_cards"]
        .as_array()
        .is_some_and(|a| a.iter().any(|v| v != "" && v != &look["card"]))
    {
        look["accessory_cards"] = req["accessory_cards"].clone();
    }
    if items.iter().any(|v| v["look"] == look) {
        return Err("该搭配已保存".into());
    }
    let custom = ui.get_save_name();
    let name = if !custom.trim().is_empty() {
        custom.trim().chars().take(48).collect::<String>()
    } else if req["parts"].is_object() {
        wardrobe::describe(&req["parts"])
    } else {
        format!("{} · {}% · {}", s(base, "label"), ui.get_mix_size() as f32 / 10., items.len() + 1)
    };
    items.push(json!({"name": name, "look": look.take()}));
    write_items(&items)?;
    ui.set_save_name("".into());
    ui.set_naming(false);
    ui.set_saved_actor(0);
    saved(ui);
    Ok(())
}

pub fn restore(ui: &Manager) -> Result<(), String> {
    let v = selected_item(ui, ui.get_mix_saved_index())?;
    if !read_items()?.contains(&v) {
        return Err("预设已变化，请重新选择".into());
    }
    let l = &v["look"];
    let mut d = data(ui);
    let missing = "保存的搭配缺少部件，请重新导入或选择";
    let bases = d["bases"].as_array().ok_or(missing)?;
    let i = bases.iter().position(|b| b["key"] == l["base"]).ok_or(missing)?;
    let base = bases[i].clone();
    let mut choices = vec![];
    let mut head = 0;
    let mut body = 0;
    let mut donor_idx = 0;
    let section = |key: &str, slot: &str| -> Result<i32, String> {
        let id = s(l, key);
        if id.is_empty() {
            return Ok(0);
        }
        Ok(1 + rows(&d, slot).iter().position(|c| c["id"] == id).ok_or(missing)? as i32)
    };
    let face = section("face_card", "faces")?;
    let hair = section("hair_card", "hairs")?;
    let bits = l["mask"].as_u64().unwrap_or(0);
    if base["looks"].is_array() {
        head = rows(&base, "looks")
            .iter()
            .position(|p| p["id"] == l["preset"] && p["head"] == l["head"]
                && (p["id"] == "catalog-outfit" || (p["body"] == l["body"]
                    && (s(l, "bodyAsset").is_empty() || p["bodyAsset"] == l["bodyAsset"]))))
            .or_else(|| rows(&base, "looks").iter().position(|p|
                p["id"] == "catalog-outfit" && p["head"] == l["head"] && !s(l, "body").is_empty()))
            .ok_or(missing)?;
        if base["looks"][head]["body"] != l["body"] {
            body = 1 + rows(&base, "bodies")
                .iter()
                .position(|p| p["id"] == l["body"])
                .ok_or(missing)?;
        }
        let donors = rows(&d, "donors");
        if !s(l, "card").is_empty() {
            donor_idx = 1
                + donors
                    .iter()
                    .position(|p| p["id"] == l["card"] && p["mask"].as_u64().unwrap_or(0) & (bits & 16) == (bits & 16))
                    .ok_or(missing)?;
        }
        for (k, id) in restored_ids(l, bits).iter().enumerate() {
            if bits & (1 << k) != 0 && !donors.iter().any(|p| p["id"] == *id && p["mask"].as_u64().unwrap_or(0) & (1 << k) != 0) {
                return Err(missing.into());
            }
        }
    } else if base["full"].is_array() {
        head = rows(&base, "full").iter().position(|p| p["id"] == l["card"]).ok_or(missing)?;
    } else {
        let people = rows(&d, "people");
        let j = base["person"].as_u64().ok_or(missing)? as usize;
        if j >= people.len() {
            return Err(missing.into());
        }
        // Anchor the slot choices to the saved dress, not the entry card.
        let presets = rows(&people[j], "presets");
        let anchor = presets.iter().find(|p| p["parts"] == l["parts"])
            .or_else(|| presets.iter().find(|p| p["parts"]["dress"] == l["parts"]["dress"]));
        if let Some(p) = anchor {
            d["selected"] = p["id"].clone();
            d["source_card"] = p["id"].clone();
        }
        let local = scoped(&people, j, &d["selected"], false);
        let cross = l["cross"] == true
            || l["parts"].as_object().ok_or(missing)?.iter().any(|(k, v)| {
                !rows(&local, "slots")
                    .iter()
                    .any(|r| r["key"] == *k && rows(r, "choices").iter().any(|c| c["id"] == *v))
            });
        let person = scoped(&people, j, &d["selected"], cross);
        let slots = rows(&person, "slots");
        if l["parts"].as_object().ok_or(missing)?.iter().any(|(key, id)|
            id != "" && !slots.iter().any(|slot| slot["key"] == *key)) {
            return Err(missing.into());
        }
        for slot in slots {
            let id = s(&l["parts"], s(&slot, "key"));
            choices.push(rows(&slot, "choices").iter().position(|c| c["id"] == id).ok_or(missing)?);
        }
        ui.set_cross_parts(cross);
    }
    if base["looks"].is_array() {
        d["donor_target"] = l["card"].clone();
        d["native_char"] = base["looks"][head]["character"].clone();
        d["native_preset"] = l["preset"].clone();
    }
    let is_native = base["looks"].is_array();
    let is_full = base["full"].is_array();
    let visible = sync_visible_bases(ui, &mut d, is_native);
    ui.set_mix_data(d.to_string().into());
    ui.set_wear_mode(is_native);
    ui.set_mix_full(is_full);
    ui.set_mix_pick_native(is_native && donor_idx > 0);
    if !is_full {
        let vis_idx = visible.iter().position(|&bi| bi == i).ok_or(missing)?;
        ui.set_mix_base(vis_idx as i32);
    }
    ui.set_mix_donor(donor_idx as i32);
    select_base(ui);
    ui.set_mix_head(head as i32);
    ui.set_mix_body(body as i32);
    if ui.get_wear_mode() {
        ui.set_mix_face(face);
        ui.set_mix_hair(hair);
        ui.set_mix_size(
            l["size"]
                .as_i64()
                .or_else(|| base["looks"][head]["headPermille"].as_i64())
                .unwrap_or(1000)
                .clamp(750, 1300) as i32,
        );
        ui.set_mix_replace(bits & 16 != 0);
        ui.set_wear_head(bits & 1 != 0);
        ui.set_wear_eyes(bits & 2 != 0);
        accessory_rows(ui, &d, &restored_ids(l, bits));
    }
    for (i, n) in choices.iter().enumerate() {
        wardrobe::action(ui, "outfit-pick", &format!("{i}:{n}"));
    }
    saved(ui);
    let shown: Vec<Value> = serde_json::from_str(ui.get_saved_data().as_str()).unwrap_or_default();
    ui.set_mix_saved_index(shown.iter().position(|item| item == &v).map_or(0, |i| i as i32 + 1));
    ui.set_closet_tab(2);
    Ok(())
}

fn restored_ids(l: &Value, bits: u64) -> [String; 4] {
    std::array::from_fn(|i| {
        if bits & (1 << i) == 0 {
            String::new()
        } else {
            l["accessory_cards"][i]
                .as_str()
                .unwrap_or(s(l, "card"))
                .to_owned()
        }
    })
}

#[test]
fn wardrobe_scopes_preserve_presets_and_gate_foreign_parts() {
    let people = vec![
        json!({
            "actor": "a",
            "presets": [
                {"id": "a1", "parts": {"dress": "1", "hair": "short"}},
                {"id": "a2", "parts": {"dress": "1", "hair": "long"}},
                {"id": "a3", "parts": {"dress": "2", "hair": "other"}}
            ],
            "slots": [
                {"key": "dress", "choices": [{"id": "1"}, {"id": "2"}]},
                {"key": "hair", "choices": [{"id": "short"}, {"id": "long"}, {"id": "other"}]}
            ]
        }),
        json!({"actor": "b", "name": "B", "slots": [{"key": "hair", "choices": [{"id": "foreign", "label": "F"}]}]}),
    ];
    let local = scoped(&people, 0, &json!("a2"), false);
    assert_eq!(rows(&local, "presets").len(), 2);
    assert_eq!(rows(&local["slots"][0], "choices").len(), 1);
    assert_eq!(rows(&local["slots"][1], "choices").len(), 2);
    let cross = scoped(&people, 0, &json!("a2"), true);
    assert_eq!(cross["slots"][1]["choices"][3]["label"], "F");
    assert_eq!(cross["slots"][1]["choices"][3]["sourceName"], "B");
    assert_eq!(rows(&scoped(&people, 0, &json!("a3"), false), "presets").len(), 1);
}
