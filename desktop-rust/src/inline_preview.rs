use super::{external, legacy, rows, wardrobe, Manager};
use serde_json::{json,Value};
use slint::ComponentHandle;
use std::{cell::RefCell,io::{self,Read,Write},os::windows::process::CommandExt,
    process::{Command,Stdio},sync::{Arc,Mutex,mpsc::{self,SyncSender}}};

const WIDTH:u32=400;
const HEIGHT:u32=500;
#[derive(Clone,PartialEq)]
struct Request { selection:Arc<Value>, view:[f32;6], cpu:bool }
const FRONT:[f32;6]=[0.,0.,1.,0.,0.,0.];

struct Session {
    pending: Arc<Mutex<Request>>,
    signal: SyncSender<()>,
}
thread_local! {static ACTIVE:RefCell<Option<Session>>=const {RefCell::new(None)};}

fn start(ui:&Manager, first:Request)->Session {
    let (signal,rx)=mpsc::sync_channel(1);
    let pending=Arc::new(Mutex::new(first));
    let shared=pending.clone();
    let weak=ui.as_weak();
    let library=external::folder();
    std::thread::spawn(move||{
        let root=library.parent().unwrap();
        let run=||->io::Result<()>{
            let python=root.join("ResourceBackend/.venv/Scripts/python.exe");
            #[cfg(test)]
            let python=std::env::var_os("ACTORS_TEST_PYTHON").map(std::path::PathBuf::from).unwrap_or(python);
            let mut child=Command::new(python)
                .args(["-I","-B","-X","utf8"]).arg(root.join("ModelPreview/inline.py"))
                .arg(&library).creation_flags(0x08000000)
                .stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn()?;
            let mut input=child.stdin.take().unwrap();
            let mut output=child.stdout.take().unwrap();
            let mut loaded=None;
            while rx.recv().is_ok(){
                let mut request=shared.lock().unwrap().clone();
                while rx.try_recv().is_ok(){request=shared.lock().unwrap().clone();}
                let changed=loaded.as_ref()!=Some(&(request.selection.clone(),request.cpu));
                let selection=if changed {Some(request.selection.as_ref())}else{None};
                writeln!(input,"{}",json!({"selection":selection,"view":request.view,"backend":if request.cpu{"cpu"}else{"gpu"}}))?;
                let mut header=[0;4];
                output.read_exact(&mut header)?;
                let flag=u32::from_le_bytes(header);
                let software=flag&0x80000000!=0;
                let count=(flag&0x7fffffff) as usize;
                if count>4096{return Err(io::ErrorKind::InvalidData.into())}
                let mut data=vec![0;if count==0{(WIDTH*HEIGHT*3) as usize}else{count}];
                output.read_exact(&mut data)?;
                loaded=if count==0{Some((request.selection.clone(),request.cpu))}else{None};
                let id=Arc::downgrade(&shared);
                let _=weak.upgrade_in_event_loop(move|ui|{
                    ACTIVE.with(|slot|{
                        let active=slot.borrow();
                        let Some(session)=active.as_ref() else{return};
                        if !id.ptr_eq(&Arc::downgrade(&session.pending)) ||
                            {let q=session.pending.lock().unwrap();q.selection!=request.selection||q.cpu!=request.cpu}{return}
                        if count==0{ui.set_preview_software(software);}
                        ui.set_inline_note(if count==0{"".into()}else{String::from_utf8_lossy(&data).into_owned().into()});
                        ui.set_inline_image(if count==0{
                            slint::Image::from_rgb8(slint::SharedPixelBuffer::<slint::Rgb8Pixel>::clone_from_slice(&data,WIDTH,HEIGHT))
                        }else{Default::default()});
                    })
                });
            }
            drop(input);
            child.wait()?;
            Ok(())
        };
        if run().is_err(){
            let _=weak.upgrade_in_event_loop(move|ui|ACTIVE.with(|slot|{
                if slot.borrow().as_ref().is_some_and(|s|Arc::ptr_eq(&s.pending,&shared)){
                    slot.replace(None);
                    ui.set_inline_image(Default::default());
                    ui.set_inline_note("3D 组件已停止，请切换到示例后重试".into());
                }
            }));
        }
    });
    Session{pending,signal}
}

pub(super) fn camera(dx:f32,dy:f32,mode:i32){
    ACTIVE.with(|slot|{
        let active=slot.borrow();
        let Some(session)=active.as_ref() else{return};
        let mut req=session.pending.lock().unwrap();
        let v=&mut req.view;
        match mode{
            0=>{v[0]+=dx*0.6;v[1]+=dy*0.6;}
            1=>{v[3]+=dx;v[4]+=dy;}
            2=>v[2]=(v[2]*1.15_f32.powf(dy.signum())).clamp(0.15,25.),
            3=>{let head=1.-v[5];*v=FRONT;v[5]=head;}
            5=>{*v=FRONT;v[5]=0.;}
            6=>{*v=FRONT;v[5]=1.;}
            _=>*v=FRONT,
        }
        let _=session.signal.try_send(());
    })
}

fn selection(ui:&Manager,snapshot:&Value)->Option<Value>{
    if !ui.get_mix_data().is_empty(){return super::outfit::request(ui)}
    if ui.get_wear_mode(){
        let preset=rows(snapshot,"presets").get(ui.get_ext_preset() as usize)?.clone();
        let game=legacy::music::game_root().ok()?;
        Some(json!({"native":preset,"game":game,"mask":wardrobe::wear_mask(ui),"card":ui.get_wear_source().as_str()}))
    }else{
        let people=serde_json::from_str::<Vec<Value>>(ui.get_outfit_data().as_str()).ok()?;
        wardrobe::request(ui,people.get(ui.get_outfit_person() as usize)?)
    }
}

pub(super) fn refresh(ui:&Manager,snapshot:&Value){
    ACTIVE.with(|slot|{
        let mut active=slot.borrow_mut();
        if !ui.get_outfit_open()||!ui.get_inline_enabled(){
            *active=None;
            ui.set_inline_image(Default::default());
            ui.set_inline_note("".into());
            return
        }
        let Some(data)=selection(ui,snapshot) else{
            *active=None;
            ui.set_inline_image(Default::default());
            ui.set_inline_note(if ui.get_wear_mode(){"请选择原生预设"}else{"请选择完整搭配"}.into());
            return
        };
        let request=Request{selection:Arc::new(data),view:FRONT,cpu:ui.get_preview_cpu()};
        let session=active.get_or_insert_with(||start(ui,request.clone()));
        let mut req=session.pending.lock().unwrap();
        if req.selection==request.selection && req.cpu==request.cpu && ui.get_inline_image().size().width>0 && ui.get_inline_note().is_empty(){return}
        req.cpu=request.cpu;
        req.selection=request.selection;
        if ui.get_inline_image().size().width==0{ui.set_inline_note("正在更新搭配…".into());}
        let _=session.signal.try_send(());
    });
}
