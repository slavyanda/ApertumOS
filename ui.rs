use core::ffi::{CStr, c_char};

#[repr(C)]
pub struct Colors {
    pub white: u32,
    pub muted: u32,
    pub mint: u32,
    pub ink: u32,
    pub light: u32,
}

unsafe extern "win64" {
    #[link_name = "hit"]
    fn c_hit(x: i32, y: i32, w: i32, h: i32) -> i32;
    #[link_name = "card"]
    fn c_card(x: i32, y: i32, w: i32, h: i32, color: u32);
    #[link_name = "glass"]
    fn c_glass(x: i32, y: i32, w: i32, h: i32, radius: i32, color: u32, alpha: i32);
    #[link_name = "button"]
    fn c_button(x: i32, y: i32, w: i32, label: *const c_char, selected: i32);
    #[link_name = "text"]
    fn c_text(x: i32, y: i32, color: u32, label: *const c_char, scale: i32) -> i32;
    #[link_name = "mix"]
    fn c_mix(a: u32, b: u32, amount: i32) -> u32;
    fn num(value: i32) -> *const c_char;
    fn rnd() -> u32;
}

// Horizon's UI primitives run on the main loop, and consume strings during the call.
pub fn hit(x: i32, y: i32, w: i32, h: i32) -> bool {
    unsafe { c_hit(x, y, w, h) != 0 }
}

pub fn card(x: i32, y: i32, w: i32, h: i32, color: u32) {
    unsafe { c_card(x, y, w, h, color) };
}

pub fn glass(x: i32, y: i32, size: i32, radius: i32, color: u32) {
    unsafe { c_glass(x, y, size, size, radius, color, 256) };
}

pub fn button(x: i32, y: i32, w: i32, label: &CStr, selected: bool) {
    unsafe { c_button(x, y, w, label.as_ptr(), i32::from(selected)) };
}

pub fn text(x: i32, y: i32, color: u32, label: &CStr, scale: i32) -> i32 {
    unsafe { c_text(x, y, color, label.as_ptr(), scale) }
}

pub fn txt(x: i32, y: i32, color: u32, label: &CStr) -> i32 {
    text(x, y, color, label, 1)
}

pub fn number(x: i32, y: i32, color: u32, value: i32, scale: i32) {
    unsafe { c_text(x, y, color, num(value), scale) };
}

pub fn random() -> u32 {
    unsafe { rnd() }
}

pub fn mix(a: u32, b: u32, amount: i32) -> u32 {
    unsafe { c_mix(a, b, amount) }
}
