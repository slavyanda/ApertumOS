#![cfg_attr(not(test), no_std)]

mod calculator;
mod games;
#[cfg(not(test))]
mod ui;
mod webtext;

#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    loop {
        core::hint::spin_loop();
    }
}
