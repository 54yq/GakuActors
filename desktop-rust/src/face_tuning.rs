//! Project the plugin's per-import face controls. No local fitting or file writes.
use super::{flag, s, Manager, State, Work};
use serde_json::{json, Value};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

#[derive(PartialEq, Clone, Copy)]
struct Target(i64, i64, u64);

#[derive(Default)]
pub(super) struct Preview {
    target: Option<Target>,
    pending: Option<(u64, Instant)>,
    last: u64,
}

fn selected<'a>(snapshot: &'a Value, actor: &Value) -> Option<(Target, &'a Value)> {
    let scene = actor["scene"].as_i64()?;
    let instance = actor["instance"].as_i64()?;
    let row = snapshot["face_tuning"].as_array()?.iter().find(|r| {
        r["scene"] == scene && r["instance"] == instance
    })?;
    Some((Target(scene, instance, row["generation"].as_u64()?), row))
}

pub(super) fn replaces(previous: &Value, current: &Value) -> bool {
    current["action"] == "face_tune" && previous["action"] == "face_tune"
        && previous["save"] == false && current["save"] == false
        && ["scene", "instance", "generation"].iter().all(|k| previous[*k] == current[*k])
}

impl State {
    pub(super) fn render_face(&mut self, ui: &Manager) {
        let row = self.actor_value().and_then(|actor| selected(&self.snapshot, &actor));
        let Some((target, values)) = row.filter(|_| self.connected && flag(&self.snapshot, "admitted")
            && flag(&self.snapshot, "runtime") && !flag(&self.snapshot, "faulted")) else {
            ui.set_face_tuning_ready(false);
            self.face_preview.pending = None;
            self.face_preview.target = None;
            return;
        };
        ui.set_face_tuning_ready(true);
        ui.set_face_enabled(!flag(&self.snapshot, "busy"));
        let preview = &mut self.face_preview;
        if preview.target != Some(target) {
            preview.target = Some(target);
            preview.pending = None;
        }
        // An older poll can arrive while dragging. Keep the draft until the
        // game thread acknowledges this exact request or the target changes.
        if let Some((serial, sent)) = preview.pending {
            if self.snapshot["face_ack"] != serial && self.snapshot["face_rejected"] != serial
                && sent.elapsed() < Duration::from_secs(2) {
                return;
            }
            preview.pending = None;
        }
        ui.set_face_base(values["base"].as_f64().unwrap_or(128.) as f32);
        ui.set_face_strength(values["shade"].as_f64().unwrap_or(1.) as f32 * 100.);
        ui.set_face_message(s(values, "message").into());
    }

    pub(super) fn edit_face(&mut self, ui: &Manager, op: &str) {
        if !self.connected || !ui.get_face_tuning_ready() || !ui.get_face_enabled() { return; }
        let Some(actor) = self.actor_value() else { return };
        let Some((target, values)) = selected(&self.snapshot, &actor) else { return };
        let preview = &mut self.face_preview;
        if preview.target != Some(target) { return; }
        let mut base = ui.get_face_base().round() as i32;
        let mut strength = ui.get_face_strength();
        match op {
            "128" | "160" | "188" | "205" => base = op.parse().unwrap(),
            "+" => base += 1,
            "-" => base -= 1,
            "reset" => {
                base = values["initial_base"].as_i64().unwrap_or(128) as i32;
                strength = values["initial_shade"].as_f64().unwrap_or(1.) as f32 * 100.;
            }
            "preview" | "save" => (),
            _ => return,
        }
        let base = base.clamp(0, 255);
        let strength = strength.clamp(0., 100.);
        let now = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_micros() as u64;
        let serial = now.max(preview.last + 1);
        let request = json!({"version":1, "action":"face_tune", "scene":target.0,
            "instance":target.1, "generation":target.2, "base":base,
            "shade":strength / 100., "save":op == "save", "serial":serial});
        if self.tx.as_ref().is_some_and(|tx| tx.try_send(Work::Command(request)).is_ok()) {
            preview.last = serial;
            preview.pending = Some((serial, Instant::now()));
            ui.set_face_base(base as f32);
            ui.set_face_strength(strength);
            ui.set_face_message(if op == "save" { "正在保存…" } else { "" }.into());
        } else {
            self.message = "操作队列忙，请稍后重试。".into();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn coalesce_only_consecutive_previews_for_same_import() {
        let a = json!({"action":"face_tune","scene":-4,"instance":-7,"generation":9,"save":false});
        assert!(replaces(&a, &a));
        for (field, value) in [("save", json!(true)), ("instance", json!(8)),
            ("scene", json!(-5)), ("generation", json!(10)), ("action", json!("move"))] {
            let mut b = a.clone();
            b[field] = value;
            assert!(!replaces(&a, &b) && !replaces(&b, &a));
        }
        assert!(selected(&json!({"face_tuning":[a]}), &json!({"scene":-3,"instance":-7})).is_none());
        assert!(selected(&json!({}), &a).is_none());
    }
}
