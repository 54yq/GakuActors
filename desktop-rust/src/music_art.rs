use std::{collections::HashMap, path::{Path,PathBuf},sync::mpsc};
use slint::{Image,SharedPixelBuffer,Rgba8Pixel};

type Key = (String,String,bool);
struct Background {
    singer:String,
    fingerprint:u64,
    asset:(PathBuf,Image),
}
#[derive(Default)]
pub(super) struct Artwork {
    covers:HashMap<Key,(PathBuf,Image)>,
    backgrounds:HashMap<String,Vec<Background>>,
    choices:HashMap<String,u64>,
}
type Bitmap = (Key,PathBuf,image::RgbaImage);

fn song_key(name:&str)->Option<(String,String)> {
    let body=name.strip_prefix("sud_music_general_").or_else(||name.strip_prefix("sud_music_live_"))
        .or_else(||name.strip_prefix("sud_bgm_adv_inst-")).or_else(||name.strip_prefix("sud_bgm_adv_"))?;
    let mut parts=body.split(['-','_','.']);
    let group=parts.next()?;
    let number=parts.next()?;
    let singer=parts.next().unwrap_or("");
    // Instrumental story tracks may end at the song number.
    let singer=if singer=="awb"{""}else{singer};
    Some((format!("{group}{number}"),singer.into()))
}
fn asset_key(path:&Path)->Option<Key>{
    let stem=path.file_stem()?.to_str()?;
    if let Some(rest)=stem.strip_prefix("img_general_live_music-"){
        let (id,variant)=rest.rsplit_once('_')?;
        if !matches!(variant,"a"|"b"|"c"|"d"|"a-before"){return None}
        let mut parts=id.split('-');
        let group=parts.next()?;
        let singer=parts.next().unwrap_or("");
        let number=parts.next()?;
        return Some((format!("{}{number}",if group=="char"{singer}else{group}),singer.into(),true))
    }
    let rest=stem.strip_prefix("env_3d_live_")?;
    let (base,kind)=rest.rsplit_once('_')?;
    let (stage,singer)=base.split_once('_').unwrap_or((base,""));
    Some((stage.split_once('-')?.0.into(),singer.into(),match kind{"live"=>true,"jacket"=>false,_=>return None}))
}
// Stage packs the full 16:9 Live frame in a 2:1 texture.
fn frame_height(width:u32,height:u32)->u32{
    if width==2*height {width*9/16} else {height}
}
fn export_bytes(path:&Path,bg:bool)->Result<Vec<u8>,String>{
    let bytes=std::fs::read(path).map_err(|e|e.to_string())?;
    if !bg{return Ok(bytes)}
    let img=image::load_from_memory(&bytes).map_err(|e|e.to_string())?;
    let height=frame_height(img.width(),img.height());
    let restored=if height==img.height(){img}else{img.resize_exact(img.width(),height,image::imageops::FilterType::Lanczos3)};
    let mut output=std::io::Cursor::new(Vec::new());
    restored.write_to(&mut output,image::ImageFormat::Png).map_err(|e|e.to_string())?;
    Ok(output.into_inner())
}
pub(super) struct Loader {
    images:mpsc::Receiver<Bitmap>,
    priority:mpsc::Sender<String>,
    last:String,
}
pub(super) fn load()->Loader{
    let (priority,requests)=mpsc::channel::<String>();
    let (tx,rx)=mpsc::sync_channel(24);
    std::thread::spawn(move||{
        let Ok(root)=super::music::game_root() else{return};
        let Ok(files)=std::fs::read_dir(root.join("GakuLoader/plugins/GakuStage/UI/covers")) else{return};
        let mut paths:Vec<_>=files.flatten().filter_map(|f|{
            let p=f.path();
            Some((asset_key(&p)?,p))
        }).collect();
        paths.sort_by_key(|(k,p)|(k.2,p.extension().is_some_and(|x|x=="png"),p.clone()));
        paths.reverse();
        while !paths.is_empty() {
            if let Some((song,singer))=requests.try_iter().last().and_then(|s|song_key(&s)){
                paths.sort_by_key(|((id,who,_),_)| {
                    if id!=&song {0} else if who==&singer {2} else if who.is_empty(){1} else {0}
                });
            }
            let (key,path)=paths.pop().unwrap();
            let size=if key.2{512}else{144};
            if let Ok(img)=image::open(&path){
                let preview=if key.2{
                    let w=size.min(img.width());
                    img.thumbnail_exact(w,frame_height(img.width(),img.height())*w/img.width())
                }else{img.thumbnail(size,size)};
                if tx.send((key,path,preview.into_rgba8())).is_err(){break}
            }
        }
    });
    Loader{images:rx,priority,last:String::new()}
}
impl Artwork {
    pub(super) fn update(&mut self,loader:&mut Loader,selected:&str)->bool{
        if loader.last!=selected{
            loader.last=selected.to_string();
            let _=loader.priority.send(loader.last.clone());
        }
        let rx=&loader.images;
        let mut changed=false;
        for (key,path,img) in rx.try_iter().take(32){
            let pixels=SharedPixelBuffer::<Rgba8Pixel>::clone_from_slice(img.as_raw(),img.width(),img.height());
            let asset=(path,Image::from_rgba8(pixels));
            if key.2 {
                use std::hash::{Hash,Hasher};
                let mut hash=std::collections::hash_map::DefaultHasher::new();
                img.as_raw().hash(&mut hash);
                self.backgrounds.entry(key.0).or_default().push(Background{
                    singer:key.1,fingerprint:hash.finish(),asset,
                });
            }else{
                self.covers.entry(key).or_insert(asset);
            }
            changed=true;
        }
        changed
    }
    fn variants(&self,name:&str)->(Vec<&Background>,usize){
        let Some((song,singer))=song_key(name) else{return Default::default()};
        let Some(items)=self.backgrounds.get(&song) else{return Default::default()};
        // Unqualified all-song backdrops often duplicate one specific soloist.
        // Only individual songs encode their singer in the stage ID itself.
        let solo_stage=!song.starts_with("all") && !song.starts_with("unit");
        let mut ordered:Vec<_>=items.iter().filter(|item|{
            if !item.singer.is_empty(){return item.singer==singer}
            singer.is_empty() || singer=="all" || song.starts_with("unit") ||
                (solo_stage && song.trim_end_matches(|c:char|c.is_ascii_digit())==singer)
        }).collect();
        ordered.sort_by_key(|item|{
            let small=item.asset.0.extension().is_some_and(|x|x=="png");
            (small,!item.singer.is_empty(),&item.asset.0)
        });
        let mut seen=std::collections::HashSet::new();
        ordered.retain(|item|seen.insert(item.fingerprint));
        let index=ordered.iter().position(|item|self.choices.get(name)==Some(&item.fingerprint)).unwrap_or(0);
        (ordered,index)
    }
    pub(super) fn position(&self,name:&str)->(usize,usize){
        let (items,index)=self.variants(name);
        (index+1,items.len())
    }
    pub(super) fn step(&mut self,name:&str,forward:bool){
        let (items,index)=self.variants(name);
        if items.len()<2{return}
        let offset=if forward{1}else{items.len()-1};
        let selected=items[(index+offset)%items.len()].fingerprint;
        self.choices.insert(name.into(),selected);
    }
    fn find(&self,name:&str,bg:bool)->Option<&(PathBuf,Image)>{
        let (song,singer)=song_key(name)?;
        if bg{
            let (items,index)=self.variants(name);
            return items.get(index).map(|item|&item.asset)
        }
        self.covers.get(&(song.clone(),singer,bg)).or_else(||self.covers.get(&(song,String::new(),bg)))
    }
    pub(super) fn preview(&self,name:&str,bg:bool)->Image{
        self.find(name,bg).map(|a|a.1.clone()).unwrap_or_default()
    }
    pub(super) fn save(&self,name:&str,bg:bool)->Result<Option<PathBuf>,String>{
        use std::io::Write;
        let (src,_)=self.find(name,bg).ok_or("图片不可用")?;
        let output=if bg{src.with_extension("png")}else{src.clone()};
        let ext=output.extension().and_then(|s|s.to_str()).ok_or("图片格式未知")?;
        let file_name=output.file_name().and_then(|s|s.to_str()).ok_or("图片文件名无效")?;
        let Some(mut dst)=(unsafe{crate::legacy::choose_media_path(std::ptr::null_mut(),file_name,ext)})else{return Ok(None)};
        dst.set_extension(ext);
        let bytes=export_bytes(src,bg)?;
        let mut file=std::fs::File::create_new(&dst).map_err(|e|format!("无法新建图片，请检查文件名是否重复。{e}"))?;
        file.write_all(&bytes).map_err(|e|e.to_string())?;
        Ok(Some(dst))
    }
}
#[test]
fn stage_keys(){
    for (song,file,bg) in [
        ("sud_music_live_hmsz-006-hmsz_true-001","env_3d_live_hmsz006-00-noon_live.webp",true),
        ("sud_music_general_all-001-hski_game.awb","env_3d_live_all001-00-noon_hski_jacket.webp",false),
        ("sud_music_general_unit-001-ttmr_game.awb","env_3d_live_unit001-00-night_ttmr_live.webp",true)
    ] {
        let (id,singer)=song_key(song).unwrap();
        let (stage,who,kind)=asset_key(Path::new(file)).unwrap();
        assert!(id==stage && (who.is_empty()||who==singer) && kind==bg);
    }
}

#[test]
fn picture_dimensions(){
    assert_eq!(frame_height(1024,512),576);
    assert_eq!(frame_height(256,128),144);
    assert_eq!(frame_height(1920,1080),1080);
    let Some(dir)=std::env::var_os("GAKU_ART_FIXTURE") else{return};
    let dir=Path::new(&dir);
    for bg in [true,false]{
        let path=dir.join(if bg{"env_3d_live_hmsz006-00-noon_live.webp"}else{"env_3d_live_hmsz006-00-noon_jacket.webp"});
        let bytes=export_bytes(&path,bg).unwrap();
        if bg {
            let img=image::load_from_memory(&bytes).unwrap();
            assert_eq!((img.width(),img.height()),(1024,576));
            std::fs::write(std::env::temp_dir().join("hmsz006.png"),bytes).unwrap();
        }else{assert_eq!(bytes,std::fs::read(path).unwrap())}
    }
}

#[test]
fn cycle_preserves_song_and_download_path(){
    let mut art=Artwork::default();
    let name="sud_music_live_all-001-hski_normal-001";
    for (singer,path,fingerprint) in [("","generic.webp",9),("ttmr","other.webp",8),("hski","b.png",3),("hski","live.webp",1),("hski","a.png",2)]{
        art.backgrounds.entry("all001".into()).or_default().push(Background{
            singer:singer.into(),fingerprint,asset:(path.into(),Image::default())
        });
    }
    for (index,path) in [(1,"live.webp"),(2,"a.png"),(3,"b.png"),(1,"live.webp")]{
        assert_eq!(art.position(name),(index,3));
        assert_eq!(art.find(name,true).unwrap().0,Path::new(path));
        art.step(name,true);
        assert_eq!(art.position("sud_music_live_all-001-hski_normal-002"),(1,3));
    }
    art.step(name,false);
    art.step(name,false);
    assert_eq!(art.position(name),(3,3));
    assert!(art.find("sud_music_live_all-002-hski_normal-001",true).is_none());
}

#[test]
fn shared_stage_never_inherits_another_soloist(){
    let mut art=Artwork::default();
    let solo="sud_music_live_all-003-ttmr_true-001";
    for (singer,path,id) in [("","default.webp",1),("hski","hski.webp",1),("amao","amao.webp",2)] {
        art.backgrounds.entry("all003".into()).or_default().push(Background{
            singer:singer.into(),fingerprint:id,asset:(path.into(),Image::default())
        });
    }
    assert!(art.find(solo,true).is_none());
    assert_eq!(art.position("sud_music_general_all-003-amao_game.awb"),(1,1));
    assert_eq!(art.find("sud_music_general_all-003-amao_game.awb",true).unwrap().0,Path::new("amao.webp"));
    assert_eq!(art.position("sud_music_live_all-003-all_true-001"),(1,1));
    assert_eq!(art.position("sud_music_live_all-003-hski_true-001"),(1,1));
}
