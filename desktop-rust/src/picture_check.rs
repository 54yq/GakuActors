use crate::{legacy::icons, s};
use serde_json::{json, Value};
use std::{collections::{BTreeMap, BTreeSet}, path::Path};

pub fn check(game: &Path, snapshot: &Value) -> String {
    let cache = icons::Cache::load(game);
    let mut reader = None;
    report(snapshot, |name| {
        if cache.read(name).is_ok() {
            return Ok(true);
        }
        let reader = reader.get_or_insert_with(|| icons::Reader::start(game));
        match reader {
            Ok(reader) => reader.inspect(name),
            Err(error) => Err(format!("本地资源包未能检查：{error}")),
        }
    })
}

fn report(snapshot: &Value, mut read: impl FnMut(&str) -> Result<bool, String>) -> String {
    let characters: BTreeMap<_, _> = entries(snapshot, "characters")
        .map(|row| (s(row, "id"), s(row, "name")))
        .collect();
    let mut images = BTreeMap::<String, BTreeSet<String>>::new();
    let mut unlinked = BTreeSet::new();
    let mut add = |row: &Value, kind: &str, image: String| {
        let id = s(row, "id");
        let character = s(row, "character");
        let character = characters.get(character).copied().unwrap_or(character);
        let label = format!("{character} · {kind} · {} [{id}]", s(row, "name"));
        if image.is_empty() {
            unlinked.insert(label);
        } else {
            images.entry(image).or_default().insert(label);
        }
    };
    for (table, kind) in [("bodies", "身体"), ("heads", "头部")] {
        for row in entries(snapshot, table) {
            add(row, kind, s(row, "thumbnail").to_owned());
        }
    }
    let mut runtime_presets = 0;
    for preset in entries(snapshot, "presets") {
        let (body, head) = icons::names(snapshot, &json!({
            "action": "load_thumbnail",
            "preset_id": preset["id"]
        }));
        if body.is_empty() && head.is_empty() && !s(preset, "factory").is_empty() {
            runtime_presets += 1;
            continue;
        }
        add(preset, "预设身体", body);
        add(preset, "预设头部", head);
    }
    if images.is_empty() && unlinked.is_empty() && runtime_presets == 0 {
        return "人物目录尚未就绪。请先读取人物目录，再检查图片。".into();
    }

    let total = images.len();
    let mut missing = Vec::new();
    let mut unlisted = Vec::new();
    for (name, references) in images {
        match read(&name) {
            Ok(true) => {}
            Ok(false) => {
                let references = references.into_iter().collect::<Vec<_>>().join("\n  ");
                unlisted.push(format!("{name}\n  {references}"));
            }
            Err(reason) => {
                let references = references.into_iter().collect::<Vec<_>>().join("\n  ");
                missing.push(format!("{name} · {reason}\n  {references}"));
            }
        }
    }
    let covered = total - unlisted.len();
    let mut report = format!(
        "本地可读 {}/{} 张 · 不可用或未能验证 {} 张",
        covered - missing.len(), covered, missing.len()
    );
    if !unlisted.is_empty() || !unlinked.is_empty() || runtime_presets > 0 {
        report.push_str(&format!(
            "\n清单未收录 {} 张 · 未配置图片 {} 项 · 无独立图的内置造型 {} 套",
            unlisted.len(), unlinked.len(), runtime_presets
        ));
    }
    if !missing.is_empty() {
        report.push_str("\n\n不可用或未能验证的图片\n");
        report.push_str(&missing.join("\n\n"));
    }
    if !unlisted.is_empty() {
        report.push_str("\n\n当前游戏资源清单未收录的图片\n");
        report.push_str(&unlisted.join("\n\n"));
    }
    if !unlinked.is_empty() {
        report.push_str("\n\n未配置本地预览图片的条目\n");
        report.push_str(&unlinked.into_iter().collect::<Vec<_>>().join("\n"));
    }
    report
}

fn entries<'a>(snapshot: &'a Value, key: &str) -> impl Iterator<Item = &'a Value> {
    snapshot[key].as_array().into_iter().flatten()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn checks_shared_images_once_and_reports_all_affected_entries() {
        let snapshot = json!({
            "characters": [{"id": "a", "name": "人物甲"}],
            "bodies": [{"id": "b", "character": "a", "name": "衣服", "thumbnail": "shared"}],
            "heads": [
                {"id": "h1", "character": "a", "name": "头部甲", "thumbnail": "available"},
                {"id": "h2", "character": "a", "name": "头部乙"}
            ],
            "presets": [{"id": "p", "character": "a", "name": "造型", "body": "b", "head": "h1"}]
        });
        let mut checked = Vec::new();
        let result = report(&snapshot, |name| {
            checked.push(name.to_owned());
            if name == "shared" { Err("找不到文件".into()) } else { Ok(true) }
        });
        assert_eq!(checked, ["available", "shared"]);
        assert!(result.contains("本地可读 1/2 张"));
        assert!(result.contains("未配置图片 1 项"));
        assert!(result.contains("人物甲 · 身体 · 衣服 [b]"));
        assert!(result.contains("人物甲 · 预设身体 · 造型 [p]"));
        assert!(result.contains("人物甲 · 头部 · 头部乙 [h2]"));
    }

    #[test]
    fn unlisted_icons_and_factory_presets_do_not_count_as_unavailable() {
        let snapshot = json!({
            "bodies": [{"id": "b", "name": "服装", "thumbnail": "unlisted"}],
            "presets": [{"id": "p", "name": "教师", "factory": "CreateTeacherDescriptor"}]
        });
        let result = report(&snapshot, |_| Ok(false));
        assert!(result.contains("本地可读 0/0 张 · 不可用或未能验证 0 张"));
        assert!(result.contains("清单未收录 1 张 · 未配置图片 0 项 · 无独立图的内置造型 1 套"));
        assert!(result.contains("当前游戏资源清单未收录的图片\nunlisted"));
        assert!(!result.contains("预设身体"));
    }

    #[test]
    fn empty_catalog_does_not_report_success() {
        assert!(report(&json!({}), |_| panic!("unexpected read")).contains("人物目录尚未就绪"));
    }
}
