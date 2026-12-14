//! Decode one verified AFS2 track with the same clHCA as the export tool.
use std::ffi::c_void;
use std::sync::atomic::{AtomicBool, Ordering};

// Layout of clHCA_stInfo from vendor/clhca/clhca.h.
#[repr(C)]
#[derive(Default)]
struct Info {
    version: u32, header: u32, rate: u32, channels: u32, block_size: u32, blocks: u32,
    delay: u32, padding: u32, looping: u32, loop_start: u32, loop_end: u32,
    loop_delay: u32, loop_padding: u32, frames: u32, comment: *const u8, encrypted: u32,
    samples: u32, loop_from: u32, loop_to: u32,
}

extern "C" {
    fn clHCA_new() -> *mut c_void;
    fn clHCA_delete(h: *mut c_void);
    fn clHCA_isOurFile(data: *const u8, len: u32) -> i32;
    fn clHCA_DecodeHeader(h: *mut c_void, data: *const u8, len: u32) -> i32;
    fn clHCA_getInfo(h: *mut c_void, info: *mut Info) -> i32;
    fn clHCA_DecodeBlock(h: *mut c_void, data: *mut u8, len: u32) -> i32;
    fn clHCA_ReadSamples16(h: *mut c_void, dst: *mut i16);
}

struct Decoder(*mut c_void);
impl Drop for Decoder {
    fn drop(&mut self) { unsafe { clHCA_delete(self.0) } }
}

pub(super) fn decode(mut data: Vec<u8>, cancelled: &AtomicBool) -> Result<Vec<u8>, String> {
    let length = u32::try_from(data.len()).map_err(|_| "音轨过大")?;
    let header = unsafe { clHCA_isOurFile(data.as_ptr(), length) };
    if header < 8 || header as u32 > length { return Err("HCA 文件头无效".into()); }
    let handle = unsafe { clHCA_new() };
    if handle.is_null() { return Err("无法创建音频解码器".into()); }
    let decoder = Decoder(handle);
    let mut info = Info::default();
    unsafe {
        if clHCA_DecodeHeader(decoder.0, data.as_ptr(), header as u32) < 0
            || clHCA_getInfo(decoder.0, &mut info) < 0 {
            return Err("无法读取 HCA 音轨".into());
        }
    }
    let align = info.channels * 2;
    if info.header != header as u32 || info.encrypted != 0 || info.frames != 1024
        || !(1..=16).contains(&info.channels) || !(8000..=192000).contains(&info.rate)
        || info.block_size < 2 || info.blocks > (length - info.header) / info.block_size
        || u64::from(info.blocks) * 1024 != u64::from(info.samples) + u64::from(info.delay) + u64::from(info.padding)
        || info.samples == 0 || info.samples > (512 << 20) / align {
        return Err("音轨不完整或格式不受支持".into());
    }
    let size = info.samples * align;
    let mut wave = Vec::with_capacity(44 + size as usize);
    wave.extend(b"RIFF");
    wave.extend((size + 36).to_le_bytes());
    wave.extend(b"WAVEfmt \x10\0\0\0\x01\0");
    wave.extend((info.channels as u16).to_le_bytes());
    wave.extend(info.rate.to_le_bytes());
    wave.extend((info.rate * align).to_le_bytes());
    wave.extend((align as u16).to_le_bytes());
    wave.extend(b"\x10\0data");
    wave.extend(size.to_le_bytes());

    let mut samples = vec![0i16; (info.frames * info.channels) as usize];
    let mut skip = info.delay as usize * info.channels as usize;
    let mut left = size as usize;
    for block in data[info.header as usize..].chunks_exact_mut(info.block_size as usize).take(info.blocks as usize) {
        if cancelled.load(Ordering::Acquire) { return Err("已取消".into()); }
        // One complete block and exactly frames * channels signed samples.
        unsafe {
            if clHCA_DecodeBlock(decoder.0, block.as_mut_ptr(), info.block_size) < 0 {
                return Err("HCA 音频数据损坏".into());
            }
            clHCA_ReadSamples16(decoder.0, samples.as_mut_ptr());
        }
        let discard = skip.min(samples.len());
        skip -= discard;
        let pcm = &samples[discard..];
        // Windows x64 is little endian. Borrow only the initialized PCM bytes.
        let len = left.min(std::mem::size_of_val(pcm));
        wave.extend_from_slice(unsafe { std::slice::from_raw_parts(pcm.as_ptr().cast::<u8>(), len) });
        left -= len;
        if left == 0 { break; }
    }
    if left != 0 { return Err("音轨数据不足".into()); }
    Ok(wave)
}
