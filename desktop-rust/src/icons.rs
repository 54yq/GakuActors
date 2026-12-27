//! Persistent official PNG cache. UI reads are offline. Only the prefetch
//! worker can download manifest-listed images into the plugin cache.
use std::io::{BufRead,BufReader,Read,Write};
use std::path::{Path, PathBuf};
use std::{collections::HashMap, fs};
use std::process::{Child,ChildStdin,ChildStdout,Command,Stdio};
use serde_json::{json,Value};

pub struct Reader {child:Child,input:ChildStdin,output:BufReader<ChildStdout>}
impl Drop for Reader {fn drop(&mut self){let _=self.child.kill();let _=self.child.wait();}}
fn command(game:&Path)->Result<Command,String>{
    // Send the embedded sources over stdin instead of a large -c argument,
    // keeping well below the Windows command-line length limit.
    let bootstrap="import json,sys,types\nb=json.loads(sys.stdin.readline())\nm=types.ModuleType('music_catalog')\nexec(b['music'],m.__dict__)\nsys.modules['music_catalog']=m\nexec(b['icons'],globals())";
    let mut command = super::music::python_command()?;
    command.args(["-u", "-c", bootstrap]).arg(game);
    Ok(command)
}
fn initialize(input:&mut ChildStdin)->Result<(),String>{
    let sources=json!({"music":super::music::SCRIPT,"icons":include_str!("model_icon_cache.py")}).to_string()+"\n";
    input.write_all(sources.as_bytes()).and_then(|_|input.flush()).map_err(|e|e.to_string())
}
impl Reader {
    pub fn start(game:&Path)->Result<Self,String>{
        let mut command=command(game)?;command.stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null());
        let mut child=command.spawn().map_err(|e|format!("无法启动本地图标读取器：{e}"))?;
        let mut input=child.stdin.take().ok_or("图标输入不可用")?;initialize(&mut input)?;let output=BufReader::new(child.stdout.take().ok_or("图标输出不可用")?);
        Ok(Self{child,input,output})
    }
    pub fn read(&mut self,name:&str)->Result<super::thumbnail::Bitmap,String>{
        let reply = self.request(name, false)?;
        Self::decode_reply(&reply)
    }
    // A missing manifest record is distinct from a known image that cannot be read.
    pub fn inspect(&mut self, name: &str) -> Result<bool, String> {
        let reply = self.request(name, true)?;
        if reply["state"] == "missing_manifest_record" {
            return Ok(false);
        }
        Self::decode_reply(&reply).map(|_| true)
    }
    fn request(&mut self, name: &str, inspect: bool) -> Result<Value, String> {
        let request=json!({"name":name,"inspect":inspect}).to_string()+"\n";self.input.write_all(request.as_bytes()).and_then(|_|self.input.flush()).map_err(|e|e.to_string())?;
        let mut line=String::new();self.output.by_ref().take(750_000).read_line(&mut line).map_err(|e|e.to_string())?;
        serde_json::from_str(&line).map_err(|_| "本地图标读取器未返回有效数据".into())
    }
    fn decode_reply(reply: &Value) -> Result<super::thumbnail::Bitmap, String> {
        let data=reply["data"].as_str().unwrap_or("");if data.is_empty(){return Err(reply["status"].as_str().unwrap_or("官方图标不可用").into());}super::thumbnail::decode(data)
    }
}
pub fn build_index(game:&Path)->Result<(),String>{
    let mut command=command(game)?;command.arg("--index-only").stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::null());
    let mut child=command.spawn().map_err(|e|e.to_string())?;let mut input=child.stdin.take().ok_or("图标输入不可用")?;initialize(&mut input)?;drop(input);
    if child.wait().map_err(|e|e.to_string())?.success(){Ok(())}else{Err("本地图标目录不可用".into())}
}
pub fn background_prefetch(game:&Path)->Result<(),String>{
    let mut command=command(game)?;command.args(["--prefetch","--workers","1"]).stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::null());
    let mut child=command.spawn().map_err(|e|e.to_string())?;let mut input=child.stdin.take().ok_or("图标输入不可用")?;initialize(&mut input)?;drop(input);
    if child.wait().map_err(|e|e.to_string())?.success(){Ok(())}else{Err("部分本地图标尚未缓存".into())}
}
// Network work is separate from local discovery and never runs on the IPC thread.
pub fn fetch_missing(game:&Path, stamp:&str, round:u32)->Result<(),String>{
    let mut command=command(game)?;
    command.args(["--prefetch","--download","--auto-manifest",stamp,"--auto-round",&round.to_string()])
        .stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::null());
    let mut child=command.spawn().map_err(|e|e.to_string())?;
    let mut input=child.stdin.take().ok_or("图标输入不可用")?;
    initialize(&mut input)?;
    drop(input);
    match child.wait().map_err(|e|e.to_string())?.code() {
        Some(0 | 3) => Ok(()), // Complete, or made progress with more batches pending.
        _ => Err("仍有缩略图待补齐".into()),
    }
}
pub fn prefetch(game:&Path,download:bool)->Result<(),String>{
    let mut command=command(game)?;command.arg("--prefetch").stdin(Stdio::piped());if download{command.arg("--download");}
    let mut child=command.spawn().map_err(|e|e.to_string())?;let mut input=child.stdin.take().ok_or("图标输入不可用")?;initialize(&mut input)?;drop(input);
    if child.wait().map_err(|e|e.to_string())?.success(){Ok(())}else{Err("部分图标未预缓存成功，请查看 model-icons/prefetch-report.json".into())}
}
#[link(name = "bcrypt")]
extern "system" {
    fn BCryptHash(
        algorithm: *mut std::ffi::c_void, key: *const u8, key_len: u32,
        data: *const u8, data_len: u32, output: *mut u8, output_len: u32,
    ) -> i32;
}

fn sha256(data: &[u8]) -> Result<String, String> {
    // Windows 10+ CNG SHA-256 pseudo-handle (BCRYPT_SHA256_ALG_HANDLE).
    let mut hash = [0u8; 32];
    let len = u32::try_from(data.len()).map_err(|_| "图标数据过大")?;
    let status = unsafe {
        BCryptHash(0x41usize as _, std::ptr::null(), 0, data.as_ptr(), len,
                   hash.as_mut_ptr(), hash.len() as u32)
    };
    if status < 0 { return Err("无法校验图标缓存".into()); }
    Ok(hash.iter().map(|byte| format!("{byte:02x}")).collect())
}

#[derive(Clone, Default)]
pub struct Cache {
    root: PathBuf,
    #[cfg(test)] review_pixels: Option<PathBuf>,
    records: HashMap<String, String>,
}

impl Cache {
    pub fn load(game: &Path) -> Self {
        let root = game.join("GakuLoader/Cache/gakuactors/model-icons");
        let index: Option<Value> = fs::read(root.join("index.json")).ok()
            .and_then(|bytes| serde_json::from_slice(&bytes).ok());
        let mut records = HashMap::new();
        if let Some(rows) = index.as_ref().and_then(|v| v["records"].as_array()) {
            for row in rows {
                if let (Some(name), Some(md5)) = (row["name"].as_str(), row["md5"].as_str()) {
                    if md5.len() == 32 && md5.bytes().all(|b| b.is_ascii_hexdigit()) {
                        records.insert(name.to_owned(), md5.to_owned());
                    }
                }
            }
        }
        Self { root, records, #[cfg(test)] review_pixels: None }
    }

    // The official character portrait is independent of the active costume.
    pub fn portrait_count(&self)->String {
        fs::read(self.root.join("portraits-v1.json")).ok()
            .and_then(|raw|serde_json::from_slice::<Value>(&raw).ok())
            .and_then(|v|v["portraits"].as_object().map(|x|format!("{}/{}",x.len(),v["expected"].as_u64().unwrap_or(x.len() as u64)))).unwrap_or_else(||"未就绪".into())
    }
    fn default_portraits(&self) -> HashMap<String, slint::Image> {
        let mut images = HashMap::new();
        if self.root.as_os_str().is_empty() {return images;}
        let mut bytes = Vec::new();
        let Ok(file) = fs::File::open(self.root.join("portraits-v1.json")) else {return images;};
        if file.take(4*1024*1024+1).read_to_end(&mut bytes).is_err() || bytes.len()>4*1024*1024 {return images;}
        let Ok(index) = serde_json::from_slice::<Value>(&bytes) else {return images;};
        let Some(records) = index["portraits"].as_object() else {return images;};
        use base64::Engine;
        for (who,record) in records.iter().take(128) {
            if who.len()!=4 || !who.bytes().all(|c| c.is_ascii_alphanumeric())
                || record["name"]!=format!("img_chr_{who}_00-thumb-circle") {continue;}
            let Some(encoded) = record["png"].as_str().filter(|s|s.len()<=128*1024) else {continue;};
            let Ok(png) = base64::engine::general_purpose::STANDARD.decode(encoded) else {continue;};
            let Ok(digest) = sha256(&png) else {continue;};
            if record["png_sha256"]!=digest {continue;}
            let Ok(mut image) = super::thumbnail::decode_png(&png) else {continue;};
            if image.width!=image.height || image.width>128 {continue;}
            for pixel in image.bgra.chunks_exact_mut(4) {pixel.swap(0,2);}
            let pixels=slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(&image.bgra,image.width,image.height);
            images.insert(who.clone(), slint::Image::from_rgba8(pixels));
        }
        images
    }

    // Use the daily hairstyle only if the game has no portrait for this character.
    pub fn portraits(&self) -> HashMap<String, slint::Image> {
        let mut images = self.default_portraits();
        let mut keys: Vec<_> = self.records.keys().filter_map(|name| {
            let (who, style) = name.strip_prefix("img_cos_costume_head_")?
                .strip_suffix("_head")?.split_once('-')?;
            Some((who, style!="casl-0000", name))
        }).collect();
        keys.sort_unstable();
        for (who, _, name) in keys {
            if images.contains_key(who) { continue; }
            if let Some((w,h,rgba)) = self.list_pixels(name) {
                let pixels = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(&rgba,w,h);
                images.insert(who.to_owned(), slint::Image::from_rgba8(pixels));
            }
        }
        images
    }

    pub fn source_digest(&self, name: &str) -> &str {
        self.records.get(name).map(String::as_str).unwrap_or_default()
    }

    // A previous success report may outlive files removed from the cache.
    pub fn has_missing_png(&self) -> bool {
        self.records.iter().any(|(name, md5)| {
            let Ok(hash) = sha256(name.as_bytes()) else { return true };
            let stem = self.root.join("png").join(format!("{md5}-{}", &hash[..16]));
            !stem.with_extension("png").is_file() || !stem.with_extension("json").is_file()
        })
    }

    #[cfg(test)]
    pub fn use_review_pixels(&mut self, path:&Path) {
        self.review_pixels=Some(path.to_path_buf());
    }

    fn list_dir(&self)->PathBuf {
        #[cfg(test)]
        if let Some(dir)=&self.review_pixels {return dir.join("list-rgba-v2");}
        self.root.join("list-rgba-v2")
    }

    fn list_path(&self, name: &str) -> Option<std::path::PathBuf> {
        let md5 = self.records.get(name)?;
        let hash = sha256(name.as_bytes()).ok()?;
        Some(self.list_dir().join(format!("{md5}-{}.rgba", &hash[..16])))
    }

    fn open_list_pixels(&self, name: &str) -> Option<(u32, u32, fs::File)> {
        let mut file = fs::File::open(self.list_path(name)?).ok()?;
        let mut header = [0; 2];
        file.read_exact(&mut header).ok()?;
        let [width, height] = header.map(u32::from);
        if !(1..=192).contains(&width) || !(1..=192).contains(&height) {
            return None;
        }
        let size = (width * height * 4) as usize;
        if file.metadata().ok()?.len() != (size + header.len()) as u64 {
            return None;
        }
        Some((width, height, file))
    }

    pub fn list_pixels(&self, name: &str) -> Option<(u32, u32, Vec<u8>)> {
        let (width, height, mut file) = self.open_list_pixels(name)?;
        let mut pixels = vec![0; (width * height * 4) as usize];
        file.read_exact(&mut pixels).ok()?;
        Some((width, height, pixels))
    }

    pub fn prepare_list_pixels(&self) -> Result<(usize, usize), String> {
        self.check_pixels(false,&|_|{})
    }

    pub fn check_pixels(&self,full:bool,progress:&dyn Fn(String))->Result<(usize,usize),String>{
        let root = self.list_dir();
        fs::create_dir_all(&root).map_err(|e| e.to_string())?;
        let mut ready = 0;
        for (i,name) in self.records.keys().enumerate() {
            if full && i%25==0 {progress(format!("校验缩略图与显示缓存 {}/{}",i+1,self.records.len()));}
            if !full && self.open_list_pixels(name).is_some() {
                ready += 1;
                continue;
            }
            let existing=if full {self.list_pixels(name)} else {None};
            let Some(path) = self.list_path(name) else { continue };
            let Ok(bitmap) = self.read(name) else { continue };
            let mut bitmap = bitmap.fit(192, 192);
            for pixel in bitmap.bgra.chunks_exact_mut(4) {
                pixel.swap(0, 2);
            }
            if existing.is_some_and(|(w,h,pixels)|w==bitmap.width && h==bitmap.height && pixels==bitmap.bgra){
                ready+=1;
                continue;
            }
            let temporary = path.with_extension(format!("{}.tmp", std::process::id()));
            let result = (|| -> std::io::Result<()> {
                let mut file = fs::File::create(&temporary)?;
                file.write_all(&[bitmap.width as u8, bitmap.height as u8])?;
                file.write_all(&bitmap.bgra)?;
                drop(file);
                fs::rename(&temporary, &path)
            })();
            if let Err(error) = result {
                let _ = fs::remove_file(&temporary);
                return Err(error.to_string());
            }
            ready += 1;
        }
        Ok((ready, self.records.len()))
    }

    pub fn read(&self, name: &str) -> Result<super::thumbnail::Bitmap, String> {
        let missing = "官方图标尚未缓存";
        let md5 = self.records.get(name).ok_or(missing)?;
        let name_hash = sha256(name.as_bytes())?;
        let stem = self.root.join("png").join(format!("{md5}-{}", &name_hash[..16]));
        let mut meta_bytes = Vec::new();
        fs::File::open(stem.with_extension("json")).map_err(|_| missing)?
            .take(4097).read_to_end(&mut meta_bytes).map_err(|_| missing)?;
        let mut data = Vec::new();
        fs::File::open(stem.with_extension("png")).map_err(|_| missing)?
            .take(512 * 1024 + 1).read_to_end(&mut data).map_err(|_| missing)?;
        let invalid = "图标缓存校验失败";
        if meta_bytes.len() > 4096 || data.len() > 512 * 1024 { return Err(invalid.into()); }
        let meta: Value = serde_json::from_slice(&meta_bytes).map_err(|_| invalid)?;
        if meta["version"] != 1 || meta["name"] != name || meta["source_md5"] != md5.as_str()
            || meta["png_sha256"].as_str() != Some(sha256(&data)?.as_str()) {
            return Err(invalid.into());
        }
        super::thumbnail::decode_png(&data)
    }
}

// Only exact catalog relations are used; no filename or hairstyle guessing.
pub fn names(snapshot:&Value,request:&Value)->(String,String){
    let find=|kind:&str,id:&str|snapshot[kind].as_array().and_then(|ps|ps.iter().find(|p|p["id"].as_str()==Some(id))).and_then(|p|p["thumbnail"].as_str()).unwrap_or("").to_owned();
    if request["action"]=="load_part_thumbnail"{let id=request["part_id"].as_str().unwrap_or("");return if request["kind"]=="head"{(String::new(),find("heads",id))}else{(find("bodies",id),String::new())};}
    let preset=snapshot["presets"].as_array().and_then(|ps|ps.iter().find(|p|p["id"]==request["preset_id"]));
    let Some(p)=preset else{return (String::new(),String::new());};
    let mut body=find("bodies",p["body"].as_str().unwrap_or(""));let mut head=find("heads",p["head"].as_str().unwrap_or(""));
    if body.is_empty() {if let Some(id)=crate::people_catalog::raw_part(snapshot,"body",p["bodyAsset"].as_str().unwrap_or(""),"",""){body=find("bodies",&id);}}
    if head.is_empty() {if let Some(id)=crate::people_catalog::raw_part(snapshot,"head","",p["faceAsset"].as_str().unwrap_or(""),p["hairAsset"].as_str().unwrap_or("")){head=find("heads",&id);}}

    (body,head)
}
pub fn fill(image:&mut Option<super::thumbnail::Bitmap>,name:&str,status:&mut String,reader:&mut Option<Reader>,start_failed:&mut bool){
    if image.is_some()||name.is_empty(){return;}
    if reader.is_none()&&!*start_failed{match super::music::game_root().and_then(|root|Reader::start(&root)){Ok(value)=>*reader=Some(value),Err(_)=>*start_failed=true}}
    if let Some(reader)=reader{match reader.read(name){Ok(bitmap)=>{*image=Some(bitmap);*status="系统模型预览图 · 本地缓存".into();},Err(error)=>*status=error}}
}
#[cfg(test)]mod tests{use super::*;#[test]fn raw_heads_require_both_native_relations(){let mut s=json!({"presets":[{"id":"p","hairAsset":"hair","faceAsset":"face"}],"heads":[{"id":"h1","resource":"hair","face_resource":"face","thumbnail":"exact"},{"id":"h2","resource":"hair","face_resource":"other","thumbnail":"wrong"}]});assert_eq!(names(&s,&json!({"action":"load_thumbnail","preset_id":"p"})).1,"exact");s["heads"][1]["face_resource"]="face".into();assert!(names(&s,&json!({"action":"load_thumbnail","preset_id":"p"})).1.is_empty());}}
