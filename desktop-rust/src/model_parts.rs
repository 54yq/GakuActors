use super::{legacy, s};
use serde_json::{json, Value};
use std::{collections::HashSet, io::Write, path::Path, process::Stdio};

/// The isolated interpreter receives bundled sources, never executable text from a preset.
pub fn scan(game: &Path, selected: &[String], progress:Option<&dyn Fn(String)>) -> Result<Value, String> {
    invoke(game,selected,progress,false)
}

pub fn measure(game:&Path,selection:&[String;3])->Result<i32,String>{
    let result=invoke(game,selection,None,true)?;
    result["scale"].as_i64().filter(|n|(750..=1300).contains(n))
        .map(|n|n as i32).ok_or_else(||"头部测量结果无效".into())
}

fn invoke(game:&Path,selected:&[String],progress:Option<&dyn Fn(String)>,measure:bool)->Result<Value,String>{
    let boot = r#"
import json,sys,types
from pathlib import Path
sources=json.load(sys.stdin)
try:
    for name in ['music_catalog','model_icon_cache','model_parts']:
        m=types.ModuleType(name)
        sys.modules[name]=m
        exec(sources[name],m.__dict__)
    def report(status):
        print(json.dumps({'progress':status}),flush=True)
    game=Path(sys.argv[1])
    result=m.measure_head(game,sources['selected']) if sources['measure'] else m.run(game,sources['selected'],report if sources.get('full') else None)
    print(json.dumps(result))
except Exception as e:
    print(json.dumps({'error':str(e)}))
"#;
    let mut child=legacy::music::python_command()?.args(["-c",boot]).arg(game)
        .stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null())
        .spawn().map_err(|e| e.to_string())?;
    let input=json!({"music_catalog":legacy::music::SCRIPT,
        "model_icon_cache":include_str!("model_icon_cache.py"),
        "model_parts":include_str!("model_parts.py"),"selected":selected,"measure":measure,"full":progress.is_some()});
    let write=child.stdin.take().unwrap().write_all(input.to_string().as_bytes());
    use std::io::{BufRead,BufReader};
    let mut result=Value::Null;
    for line in BufReader::new(child.stdout.take().unwrap()).lines(){
        let Ok(line)=line else{break};
        let Ok(value)=serde_json::from_str::<Value>(&line) else{continue};
        if let Some(msg)=value["progress"].as_str(){
            if let Some(send)=progress{send(msg.into());}
        }else{result=value;}
    }
    let status=child.wait().map_err(|e|e.to_string())?;
    write.map_err(|e|e.to_string())?;
    if !status.success(){return Err("模型清单读取失败".into());}
    if let Some(e)=result["error"].as_str(){return Err(e.into())}
    if !measure && !result["parts"].is_object(){return Err("无效模型清单".into())}
    Ok(result)
}

#[derive(Default)]
pub struct Catalog {
    pub data:Value,
    original:Value,
    visible:Value,
}
impl Catalog {
    pub fn cached(game: &Path) -> Option<Self> {
        let root = game.join("GakuLoader/Cache/gakuactors");
        let read = |name: &str| -> Option<Value> {
            serde_json::from_slice(&std::fs::read(root.join(name)).ok()?).ok()
        };
        let history = read("model-versions.json")?;
        let stamp = history["stamp"].as_str()?;
        if super::offline_catalog::latest_manifest(game).as_deref() != Some(stamp) {
            return None;
        }
        let recent = history["recent"].as_array()?.iter()
            .map(Value::as_str).collect::<Option<HashSet<_>>>()?;
        let mut parts = serde_json::Map::new();
        for item in history["names"].as_array()? {
            let name = item.as_str()?;
            if !name.starts_with("mdl_chr_") { return None; }
            parts.insert(name.to_owned(), json!({"recent":recent.contains(name)}));
        }
        // Older installations already have both halves of the directory.
        // Only join them when they refer to the same game manifest.
        let mut icons = serde_json::Map::new();
        if let Some(names) = history.get("costume_icons") {
            for name in names.as_array()? {
                icons.insert(name.as_str()?.to_owned(), true.into());
            }
        } else {
            let index = read("model-icons/index.json")?;
            if index["manifest"] != stamp { return None; }
            for row in index["records"].as_array()? {
                icons.insert(row["name"].as_str()?.to_owned(), true.into());
            }
        }
        if parts.is_empty() || icons.is_empty() { return None; }
        let mut catalog = Self::default();
        catalog.replace(json!({"stamp":stamp,"parts":parts,"icons":icons}));
        Some(catalog)
    }
    pub fn replace(&mut self,data:Value){self.data=data;self.original=Value::Null;}
    pub fn merge(&mut self,snapshot:&Value,local:&Value)->Value{
        let base=super::offline_catalog::merge(snapshot,local);
        if !self.data["parts"].is_object(){return base}
        if base!=self.original {
            self.original=base.clone();
            self.visible=enrich(base,&self.data);
        }
        self.visible.clone()
    }
}

// Octo can publish one cmmn icon for many distinct character models.
// The shared identifier belongs to the image only, never to the selected body.
fn part_icon(icons:&Value, stem:&str, kind:&str)->Option<(String,String)> {
    let (person,style)=stem.split_once('-')?;
    if person.is_empty() || person=="cmmn" {return None}
    let (series,number)=style.split_once('-')?;
    if number.is_empty() || !number.bytes().all(|b|b.is_ascii_digit()){return None}
    let (id,suffix)=match (kind,series) {
        ("body","cstm")=>(stem.to_owned(),"body"),
        ("hair","cstm"|"hair")=>(format!("costume_head_{stem}"),"head"),
        _=>return None,
    };
    let exact=format!("img_cos_{id}_{suffix}");
    if icons[&exact]==true{return Some((id,exact))}
    let common=format!("img_cos_cmmn-{style}_body");
    (kind=="body" && icons[&common]==true).then_some((id,common))
}

fn enrich(mut out:Value, data:&Value)->Value {
    let Some(parts)=data["parts"].as_object() else{return out};
    let mut resources=out["resources"].take().as_array().cloned().unwrap_or_default();
    let mut seen:HashSet<_>=resources.iter().map(|r|s(r,"resource").to_owned()).collect();
    for name in parts.keys() {
        if !seen.insert(name.clone()){continue}
        let Some((stem,kind))=name.strip_prefix("mdl_chr_").and_then(|x|x.rsplit_once('_')) else{continue};
        let Some((person,_))=stem.split_once('-') else{continue};
        resources.push(json!({"character":person,"kind":kind,"resource":name,"source":"Octo"}));
    }
    out["resources"]=resources.into();
    for (table,prefix,kind) in [("bodies","","body"),("heads","costume_head_","hair")] {
        let mut rows=out[table].take().as_array().cloned().unwrap_or_default();
        if kind=="body" {
            rows.retain(|r| r["provisional"]!=true || !s(r,"id").starts_with("cmmn-cstm-"));
        }
        let mut known:HashSet<_>=rows.iter().map(|r|s(r,"id").to_owned()).collect();
        let tail=format!("_{kind}");
        for name in parts.keys(){
            let Some(stem)=name.strip_prefix("mdl_chr_").and_then(|x|x.strip_suffix(&tail)) else{continue};
            let Some((id,thumb))=part_icon(&data["icons"],stem,kind) else{continue};
            if !known.insert(id.clone()){continue}
            let Some((person,no))=stem.split_once('-') else{continue};
            rows.push(json!({"id":id,"thumbnail":thumb,"name":no,"character":person,"resource":name,"provisional":true}));
        }
        for row in &mut rows {
            let id=s(row,"id").to_owned();
            let stem=id.strip_prefix(prefix).unwrap_or(&id);
            let raw=format!("mdl_chr_{stem}_{kind}");
            let asset=if !s(row,"resource").is_empty(){s(row,"resource").to_owned()}else{raw};
            let provisional=row["provisional"]==true;
            if !parts.contains_key(&asset) {
                if provisional {row["missing_model"]=true.into();row["name"]=format!("仅图片 · {stem}").into();}
                continue
            }
            if kind=="body" && data["icons"][s(row,"thumbnail")]!=true {
                if let Some((_,thumb))=part_icon(&data["icons"],stem,kind) {
                    row["thumbnail"]=thumb.into();
                }
            }
            row["resource"]=asset.clone().into();
            let mut ready=parts[&asset]["downloaded"]==true;
            if kind=="hair" {
                let face=if !s(row,"face_resource").is_empty(){s(row,"face_resource").to_owned()}
                    else if parts.contains_key(&format!("mdl_chr_{stem}_face")){format!("mdl_chr_{stem}_face")}
                    else{format!("mdl_chr_{}-base-0000_face",s(row,"character"))};
                if parts.contains_key(&face){row["face_resource"]=face.clone().into();ready &=parts[&face]["downloaded"]==true;}
                else {ready=false;if provisional {row["missing_model"]=true.into();}}
            }
            // The cached directory does not assert local file availability.
            row["downloaded"]=if parts[&asset]["downloaded"].is_boolean(){ready.into()}else{Value::Null};
            row["recent"]=parts[&asset]["recent"].clone();
            if provisional {
                row["preview"]=true.into();
                row["name"]=format!("预更新 · {}",stem.rsplit('-').next().unwrap_or(stem)).into();
            }
        }
        out[table]=rows.into();
    }
    out
}

pub fn matches(row:&Value,filter:i32)->bool{
    match filter {
        1=>row["recent"]==true,2=>row["preview"]==true,
        3=>row["downloaded"]==true,4=>row["downloaded"]==false,
        _=>true,
    }
}

pub fn selection(b:&Value,h:&Value)->Option<[String;3]>{
    let values=[s(b,"resource"),s(h,"face_resource"),s(h,"resource")];
    (b["missing_model"]!=true && h["missing_model"]!=true && values.iter().all(|x|!x.is_empty()))
        .then(||values.map(str::to_owned))
}

#[cfg(test)]
mod tests{
    use super::*;
    #[test]
    fn startup_directory_survives_plugin_snapshots_and_revalidates() {
        use std::fs;
        let root=std::env::temp_dir().join(format!("actors-parts-start-{}",std::process::id()));
        fs::create_dir(&root).unwrap();
        let base=root.join("GakuLoader/Cache/gakuactors");
        let manifest=root.join("octo/pdb/400/1/octocacheevai");
        fs::create_dir_all(manifest.parent().unwrap()).unwrap();
        fs::write(&manifest,b"first").unwrap();
        fs::create_dir_all(base.join("model-icons")).unwrap();
        let stamp=super::super::offline_catalog::latest_manifest(&root).unwrap();
        let history=base.join("model-versions.json");
        let index=base.join("model-icons/index.json");
        let asset="mdl_chr_abc-cstm-1234_body";
        let icon="img_cos_abc-cstm-1234_body";
        let mut h=json!({"stamp":stamp,"names":[asset],"recent":[asset]});
        fs::write(&history,h.to_string()).unwrap();
        fs::write(&index,json!({"manifest":"old","records":[{"name":icon}]}).to_string()).unwrap();
        assert!(Catalog::cached(&root).is_none());
        fs::write(&index,json!({"manifest":stamp,"records":[{"name":icon}]}).to_string()).unwrap();
        let plugin=json!({"catalog_revision":1,"bodies":[],"heads":[]});
        let mut legacy=Catalog::cached(&root).unwrap();
        let first=legacy.merge(&plugin,&Value::Null);
        assert_eq!(first["bodies"][0]["thumbnail"],icon);
        assert_eq!(first["bodies"][0]["recent"],true);
        assert!(first["bodies"][0]["downloaded"].is_null());
        h["costume_icons"]=json!([icon]);
        fs::write(&history,h.to_string()).unwrap();
        fs::remove_file(index).unwrap();
        let mut saved=Catalog::cached(&root).unwrap();
        assert_eq!(saved.merge(&plugin,&Value::Null),first);
        let official=json!({"catalog_revision":2,"bodies":[{"id":"abc-cstm-1234","name":"official"}]});
        let rows=saved.merge(&official,&Value::Null);
        assert_eq!(rows["bodies"].as_array().unwrap().len(),1);
        assert_eq!(rows["bodies"][0]["name"],"official");
        saved.replace(json!({"parts":{(asset):{"downloaded":true}},"icons":{(icon):true}}));
        assert_eq!(saved.merge(&plugin,&Value::Null)["bodies"][0]["downloaded"],true);
        fs::write(&manifest,b"second").unwrap();
        assert!(Catalog::cached(&root).is_none());
        fs::write(history,b"{").unwrap();
        assert!(Catalog::cached(&root).is_none());
        fs::remove_dir_all(root).unwrap();
    }
    #[test]
    fn shared_outfit_is_per_character_and_uses_specific_icon_first(){
        let base=json!({"bodies":[
            {"id":"cmmn-cstm-8888","provisional":true},
            {"id":"abc-cstm-8888","name":"正式","thumbnail":"img_cos_abc-cstm-8888_body"}
        ],"heads":[]});
        let d=json!({"icons":{"img_cos_cmmn-cstm-8888_body":true,"img_cos_xyz-cstm-8888_body":true},
            "parts":{"mdl_chr_abc-cstm-8888_body":{},"mdl_chr_xyz-cstm-8888_body":{},
                "mdl_chr_def-cstm-8888_body":{},"mdl_chr_abc-cstm-8887_body":{},
                "mdl_chr_cmmn-cstm-8888_body":{},"mdl_chr_xyz-cstm-8888_hair":{}}});
        let out=enrich(base,&d);
        let rows=out["bodies"].as_array().unwrap();
        assert_eq!(rows.len(),3);
        assert_eq!(rows[0]["name"],"正式");
        assert_eq!(rows[0]["thumbnail"],"img_cos_cmmn-cstm-8888_body");
        assert_eq!(rows.iter().find(|r| r["character"]=="xyz").unwrap()["thumbnail"],"img_cos_xyz-cstm-8888_body");
        let row=rows.iter().find(|r| r["character"]=="def").unwrap();
        assert_eq!(row["thumbnail"],"img_cos_cmmn-cstm-8888_body");
        assert_eq!(row["resource"],"mdl_chr_def-cstm-8888_body");
        assert!(out["heads"].as_array().unwrap().is_empty());
    }
    #[test]
    fn standalone_hair_keeps_face_checks_and_does_not_create_a_body(){
        let mut d=json!({"icons":{"img_cos_costume_head_abc-hair-9000_head":true},
            "parts":{"mdl_chr_abc-hair-9000_hair":{"downloaded":true},
                     "mdl_chr_abc-hair-9000_body":{},"mdl_chr_xyz-hair-9000_hair":{}}});
        let v=enrich(json!({}),&d);
        assert_eq!(v["heads"][0]["missing_model"],true);
        assert!(v["bodies"].as_array().unwrap().is_empty());
        d["parts"]["mdl_chr_abc-base-0000_face"]=json!({"downloaded":true});
        let v=enrich(json!({}),&d);
        assert_eq!(v["heads"].as_array().unwrap().len(),1);
        let h=&v["heads"][0];
        assert_eq!(h["id"],"costume_head_abc-hair-9000");
        assert_eq!(h["face_resource"],"mdl_chr_abc-base-0000_face");
        assert!(matches(h,2)&&matches(h,3));
    }
    #[test]
    fn image_only_is_blocked_and_master_wins(){
        let mut base=json!({"bodies":[{"id":"hmsz-cstm-0101","name":"现有"},{"id":"hmsz-cstm-0166","provisional":true}],"heads":[]});
        let d=json!({"icons":{"img_cos_hmsz-cstm-0167_body":true,"img_cos_costume_head_hmsz-cstm-0167_head":true},
            "parts":{"mdl_chr_hmsz-cstm-0167_body":{"downloaded":false,"recent":true},
            "mdl_chr_hmsz-cstm-0167_hair":{"downloaded":true},"mdl_chr_hmsz-base-0000_face":{"downloaded":true}}});
        let v=enrich(base.clone(),&d);
        assert_eq!(v["bodies"][1]["missing_model"],true);
        let b=&v["bodies"][2];let h=&v["heads"][0];
        assert!(matches(b,1)&&matches(b,2)&&matches(b,4)&&matches(h,3));
        assert_eq!(selection(b,h).unwrap()[1],"mdl_chr_hmsz-base-0000_face");
        base["bodies"][1]=json!({"id":"hmsz-cstm-0167","name":"正式"});
        let v=enrich(base,&d);
        assert_eq!(v["bodies"].as_array().unwrap().len(),2);
        assert_eq!(v["bodies"][1]["name"],"正式");
        assert!(!matches(&v["bodies"][1],2));
    }
}
