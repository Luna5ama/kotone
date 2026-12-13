#![no_std]

#[repr(C)]
pub struct Block {
    input: *const f32,
    output: *mut f32,
    frames: u32,
    gain: f32,
}

/// # Safety
/// The caller provides a valid block with disjoint buffers of at least frames samples.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kotone_probe(b: &Block) {
    for i in 0..b.frames as usize {
        unsafe { *b.output.add(i) = *b.input.add(i) * b.gain };
    }
}
