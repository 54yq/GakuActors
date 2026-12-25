//! One main window per desktop entry and Windows session. Helpers never
//! acquire a mutex. Check the actual executable before activating a window.
use std::{ffi::c_void, ptr::null_mut};
type Handle = *mut c_void;

#[link(name="kernel32")]
extern "system" {
    fn CreateMutexW(attrs: Handle, owned: i32, name: *const u16) -> Handle;
    fn WaitForSingleObject(handle: Handle, timeout: u32) -> u32;
    fn OpenProcess(access:u32, inherit:i32, pid:u32)->Handle;
    fn QueryFullProcessImageNameW(process:Handle,flags:u32,file:*mut u16,size:*mut u32)->i32;
    fn ReleaseMutex(handle: Handle) -> i32;
    fn CloseHandle(handle: Handle) -> i32;
}
#[link(name="user32")]
extern "system" {
    fn EnumWindows(callback: unsafe extern "system" fn(Handle,isize)->i32, data:isize) -> i32;
    fn GetWindowThreadProcessId(hwnd:Handle,pid:*mut u32)->u32;
    fn GetWindowTextW(hwnd:Handle,text:*mut u16,size:i32)->i32;
    fn IsIconic(hwnd:Handle) -> i32;
    fn ShowWindowAsync(hwnd:Handle, command:i32) -> i32;
    fn GetLastActivePopup(hwnd:Handle) -> Handle;
    fn IsWindowVisible(hwnd:Handle) -> i32;
    fn SetForegroundWindow(hwnd:Handle) -> i32;
}

fn key(music:bool) -> Vec<u16> {
    let name=if music {r"Local\GakuActors.Desktop.Music"} else {r"Local\GakuActors.Desktop.Scene"};
    name.encode_utf16().chain(Some(0)).collect()
}

// Winit may not have a native handle yet when Slint show() returns.
// Discover the final top-level window in the secondary process instead.
struct Search { music:bool, found:Handle }
unsafe extern "system" fn find(hwnd:Handle,data:isize)->i32 {
    let search=&mut *(data as *mut Search);
    let mut text=[0u16;256];
    let n=GetWindowTextW(hwnd,text.as_mut_ptr(),text.len() as i32);
    if n<=0 {return 1}
    let title=String::from_utf16_lossy(&text[..n as usize]);
    let suffix=if search.music {" · 乐库"} else {" · 场景资源管理"};
    if !title.starts_with("GakuActors") || !title.ends_with(suffix){return 1}

    let mut pid=0;
    GetWindowThreadProcessId(hwnd,&mut pid);
    let process=OpenProcess(0x1000,0,pid); // PROCESS_QUERY_LIMITED_INFORMATION
    if process.is_null(){return 1}
    let mut path=vec![0u16;32768];
    let mut len=path.len() as u32;
    let ok=QueryFullProcessImageNameW(process,0,path.as_mut_ptr(),&mut len);
    CloseHandle(process);
    if ok==0 {return 1}
    let Ok(exe)=std::env::current_exe() else{return 1};
    if !String::from_utf16_lossy(&path[..len as usize]).eq_ignore_ascii_case(&exe.to_string_lossy()){
        return 1;
    }
    search.found=hwnd;
    0
}

pub struct Owner(Handle);
impl Drop for Owner {
    fn drop(&mut self){
        unsafe { ReleaseMutex(self.0); CloseHandle(self.0); }
    }
}

pub fn acquire(music:bool)->Option<Owner>{
    let name=key(music);
    unsafe {
        let lock=CreateMutexW(null_mut(),0,name.as_ptr());
        if lock.is_null(){return None}
        // A simultaneous launch can arrive before show(). Wait only in the
        // secondary process. Take over if the first exits during startup.
        for i in 0..=100 {
            match WaitForSingleObject(lock,if i==0 {0} else {50}) {
                0 | 0x80 => return Some(Owner(lock)), // acquired or abandoned
                0x102 => (), // timeout, another UI thread owns the mutex
                _ => break,
            }
            let mut search=Search{music,found:null_mut()};
            EnumWindows(find,(&mut search as *mut Search) as isize);
            let hwnd=search.found;
            if hwnd.is_null(){continue}
            if IsIconic(hwnd)!=0 {ShowWindowAsync(hwnd,9);} // SW_RESTORE
            else if IsWindowVisible(hwnd)==0 {ShowWindowAsync(hwnd,5);}
            let popup=GetLastActivePopup(hwnd);
            SetForegroundWindow(if IsWindowVisible(popup)!=0 {popup} else {hwnd});
            break;
        }
        CloseHandle(lock);
        None
    }
}
