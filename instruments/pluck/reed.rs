#![no_std]
const OUTPUT_GAIN: f32 = 0.68279;

// Twelve damped waveguides coupled through a common soundboard.
#[repr(C)]
#[derive(Copy, Clone)]
struct StringVoice {
    line: [f32; 8192],
    pos: usize,
    len: usize,
    key: i32,
    held: bool,
    prev: f32,
}
#[repr(C)]
pub struct State {
    voices: [StringVoice; 12],
    cursor: usize,
    board: f32,
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kotone_v1(
    s: &mut State,
    l: *mut f32,
    r: *mut f32,
    frames: u32,
    sr: f32,
    params: *const f32,
    key: i32,
    hz: f32,
    vel: f32,
) {
    unsafe {
        let blend = *params;
        let damp = 0.14 + 0.0035 * *params.add(1);
        if key >= 0 {
            if vel > 0.0 {
                let v = s.voices.get_unchecked_mut(s.cursor % 12);
                s.cursor = s.cursor.wrapping_add(1);
                v.len = ((sr / hz - (1.0 - damp) + 0.5) as usize).clamp(2, 8192);
                v.pos = 0;
                v.key = key;
                v.held = true;
                v.prev = 0.0;
                let mut seed = 12345u32 + key as u32;
                for j in 0..v.len {
                    seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                    *v.line.get_unchecked_mut(j) = vel * ((seed as i32 as f32) * 4.65e-10) * 0.27;
                }
            } else {
                for v in &mut s.voices {
                    if v.key == key {
                        v.held = false;
                    }
                }
            }
        }
        for i in 0..frames as usize {
            let mut sum = 0.0;
            let mut side = 0.0;
            for v in &mut s.voices {
                if v.len == 0 {
                    continue;
                }
                let cell = v.line.get_unchecked_mut(v.pos);
                let y = *cell * damp + v.prev * (1.0 - damp);
                v.prev = *cell;
                *cell = y * (if v.held { 0.996 } else { 0.90 }) + blend * 0.003 * s.board;
                v.pos += 1;
                if v.pos == v.len {
                    v.pos = 0;
                }
                sum += y;
                side += if v.key % 2 == 0 { y } else { -y };
            }
            s.board += 0.25 * (sum / 12.0 - s.board);
            *l.add(i) = OUTPUT_GAIN * (sum + side * 0.17);
            *r.add(i) = OUTPUT_GAIN * (sum - side * 0.17);
        }
    }
}

#[cfg(target_arch = "wasm32")]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    core::arch::wasm32::unreachable()
}
