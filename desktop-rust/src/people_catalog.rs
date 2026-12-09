//! Character counts and exact links between raw models and costume records.
use serde_json::Value;
use std::collections::{BTreeMap, BTreeSet};

fn text<'a>(v: &'a Value, field: &str) -> &'a str { v[field].as_str().unwrap_or("") }
fn list<'a>(v: &'a Value, field: &str) -> impl Iterator<Item=&'a Value> { v[field].as_array().into_iter().flatten() }

#[derive(Default)]
pub struct Counts { pub bodies: usize, pub heads: usize, pub faces: usize, pub hairs: usize }
pub fn counts(snapshot: &Value) -> BTreeMap<String, Counts> {
    let mut parts: BTreeMap<String, [BTreeSet<String>; 4]> = BTreeMap::new();
    let mut add = |character: &str, index: usize, value: &str| {
        if !character.is_empty() && !value.is_empty() { parts.entry(character.into()).or_default()[index].insert(value.into()); }
    };
    for row in list(snapshot,"resources") { if text(row,"source")=="saved_preset" {continue;} if let Some(i) = ["body","face","hair"].iter().position(|k|*k==text(row,"kind")) { add(text(row,"character"),[0,2,3][i],text(row,"resource")); } }
    for row in list(snapshot,"bodies") { add(text(row,"character"),0,text(row,"resource")); }
    for row in list(snapshot,"heads") { let c=text(row,"character");add(c,1,text(row,"id"));add(c,2,text(row,"face_resource"));add(c,3,text(row,"resource")); }
    for row in list(snapshot,"models") { let c=text(row,"character");for (index,key) in [(0,"body"),(2,"face"),(3,"hair")] {add(c,index,text(row,key));} }
    parts.into_iter().map(|(id, p)| (id,Counts{bodies:p[0].len(),heads:p[1].len(),faces:p[2].len(),hairs:p[3].len()})).collect()
}

#[derive(PartialEq, Eq)]
pub struct RawChoice {
    pub asset: String,
    pub label: String,
}

#[derive(Default)]
struct RawMetadata<'a> {
    owners: BTreeSet<&'a str>,
    names: BTreeSet<&'a str>,
    visible: bool,
}

const RAW_PARTS: [&str; 3] = ["body", "face", "hair"];

fn raw_stem<'a>(asset: &'a str, kind: &str) -> Option<&'a str> {
    let (stem, suffix) = asset.strip_prefix("mdl_chr_")?.rsplit_once('_')?;
    (suffix == kind && stem.bytes().all(|b| b.is_ascii_lowercase()
        || b.is_ascii_digit() || b == b'_' || b == b'-')).then_some(stem)
}

pub fn raw_choices<'a>(snapshot: &'a Value, character: &str, cross: bool) -> [Vec<RawChoice>; 3] {
    let people: BTreeMap<_, _> = list(snapshot, "characters")
        .map(|row| (text(row, "id"), text(row, "name"))).collect();
    let bodies: BTreeMap<_, _> = list(snapshot, "bodies")
        .map(|row| (text(row, "id"), text(row, "name"))).collect();
    let heads: BTreeMap<_, _> = list(snapshot, "heads")
        .map(|row| (text(row, "id"), text(row, "name"))).collect();

    std::array::from_fn(|i| {
        let kind = RAW_PARTS[i];
        let mut choices = BTreeMap::<&str, RawMetadata>::new();
        let mut add = |asset: &'a str, owner: &'a str, name: &'a str, from_preset: bool| {
            let Some(stem) = raw_stem(asset, kind) else { return; };
            let file_owner = stem.split_once('-').map_or(stem, |(owner, _)| owner);
            let entry = choices.entry(asset).or_default();
            entry.visible |= cross || owner == character || (owner.is_empty() && file_owner == character);
            if !from_preset && !owner.is_empty() { entry.owners.insert(owner); }
            if !name.is_empty() { entry.names.insert(name); }
        };
        for row in list(snapshot, "resources").filter(|row| text(row, "kind") == kind) {
            add(text(row, "resource"), text(row, "character"), "", text(row, "source") == "saved_preset");
        }
        if i == 0 {
            for row in list(snapshot, "bodies") {
                add(text(row, "resource"), text(row, "character"), display_name(row), false);
            }
        } else {
            let field = if i == 1 { "face_resource" } else { "resource" };
            for row in list(snapshot, "heads") {
                let name = if i == 2 { display_name(row) } else { "" };
                add(text(row, field), text(row, "character"), name, false);
            }
        }
        for row in list(snapshot, "models") {
            let name = if i == 0 {
                bodies.get(text(row, "costume_id")).copied().unwrap_or("")
            } else if i == 2 {
                heads.get(text(row, "head_id")).copied().unwrap_or("")
            } else { "" };
            add(text(row, kind), text(row, "character"), name, false);
        }

        choices.into_iter().filter(|(_, meta)| meta.visible).map(|(asset, meta)| {
            let stem = raw_stem(asset, kind).unwrap_or_default();
            let (code, rest) = stem.split_once('-').unwrap_or((stem, ""));
            let family = rest.split('-').next().unwrap_or_default();
            let owner = if meta.owners.len() == 1 {
                meta.owners.first().copied().unwrap_or(code)
            } else {
                code
            };
            let person = people.get(owner).copied().filter(|name| !name.is_empty())
                .unwrap_or(if owner.is_empty() { "人物未知" } else { owner });
            let stem_body = bodies.get(stem).copied().filter(|name| !name.is_empty() && *name != stem);
            let stem_head_id = format!("costume_head_{stem}");
            let stem_head = heads.get(stem_head_id.as_str()).copied()
                .filter(|name| !name.is_empty() && *name != stem_head_id);
            let linked = meta.names.first().copied().filter(|_| meta.names.len() == 1);
            let name = match kind {
                "body" => linked.or(stem_body),
                "hair" => stem_head.or(linked).or(stem_body),
                "face" if family == "cstm" => stem_body,
                _ => None,
            };
            let category = raw_category(kind, family, name);
            let description = match name {
                Some(name) => format!("{category} · {name}"),
                None if meta.names.len() > 1 => format!("{category} · 多个组合共用"),
                None => category.to_owned(),
            };
            RawChoice { asset: asset.to_owned(), label: format!("{asset}（{person} · {description}）") }
        }).collect()
    })
}

fn display_name(row: &Value) -> &str {
    let name = text(row, "name");
    if name == text(row, "id") { "" } else { name }
}

fn raw_category(kind: &str, family: &str, name: Option<&str>) -> &'static str {
    match (kind, family) {
        ("body", "casl") => "便服",
        ("body", "schl") => "校服",
        ("body", "trng") => "训练服",
        ("body", _) => "服装",
        ("face", "base") => "基础脸部",
        ("face", "cstm") => "服装配套脸部",
        ("face", _) => "脸部变体",
        ("hair", _) if name.is_some_and(|name| name.contains("眼镜")) => "眼镜款头部",
        ("hair", _) if name.is_some_and(|name| ["耳", "发饰", "发夹", "帽", "蝴蝶结", "发箍", "头饰"].iter().any(|word| name.contains(word))) => "头饰款发型",
        ("hair", "base") => "基础发型",
        ("hair", "cstm") => "服装配套发型",
        _ => "发型／头部配件",
    }
}

// Only use direct catalog references or descriptor-to-costume links from the
// game's resolver. Several records with different icons are ambiguous.
pub fn raw_part(snapshot: &Value, kind: &str, body: &str, face: &str, hair: &str) -> Option<String> {
    let (table,resource,model_field,id_field)=if kind=="body" {("bodies",body,"body","costume_id")} else {("heads",hair,"hair","head_id")};
    if resource.is_empty() || (kind=="head" && face.is_empty()) {return None;}
    let mut ids=BTreeSet::new();
    for row in list(snapshot,table) {
        if text(row,"resource")==resource && (kind=="body" || text(row,"face_resource")==face) {ids.insert(text(row,"id").to_owned());}
    }
    for row in list(snapshot,"models") {
        if text(row,model_field)==resource && (kind=="body" || text(row,"face")==face) {ids.insert(text(row,id_field).to_owned());}
    }
    ids.remove("");
    let records:Vec<_>=list(snapshot,table).filter(|r|ids.contains(text(r,"id"))).collect();
    if records.len()==1 {return Some(text(records[0],"id").into());}
    // A shared official icon is safe even when several records reference it.
    let icons:BTreeSet<_>=records.iter().map(|r|text(r,"thumbnail")).collect();
    if !records.is_empty() && icons.len()==1 && !icons.contains("") {Some(text(records[0],"id").into())} else {None}
}

#[cfg(test)] mod tests {
    use super::*; use serde_json::json;
    #[test] fn counts_distinct_categories_and_sources() {let s=json!({"resources":[{"character":"a","kind":"body","resource":"b"},{"character":"a","kind":"body","resource":"b"},{"character":"a","kind":"face","resource":"f"}],"heads":[{"character":"a","id":"h","resource":"hair","face_resource":"f"}],"models":[{"character":"a","body":"b","hair":"hair"}]});let c=counts(&s);let c=&c["a"];assert_eq!((c.bodies,c.heads,c.faces,c.hairs),(1,1,1,1));}
    #[test] fn exact_raw_mapping_handles_shared_and_ambiguous_icons() {let mut s=json!({"bodies":[{"id":"c1","thumbnail":"one"},{"id":"c2","thumbnail":"two"}],"heads":[{"id":"h1","thumbnail":"head"}],"models":[{"body":"body","face":"face","hair":"hair","costume_id":"c1","head_id":"h1"}]});assert_eq!(raw_part(&s,"body","body","",""),Some("c1".into()));assert_eq!(raw_part(&s,"head","","face","hair"),Some("h1".into()));s["models"].as_array_mut().unwrap().push(json!({"body":"body","costume_id":"c2"}));assert_eq!(raw_part(&s,"body","body","",""),None);}
}
