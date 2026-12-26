#![cfg_attr(not(test), no_std)]

// SAFETY: This symbol has a single definition and matches Core/Inc/foc_rust.h.
#[unsafe(no_mangle)]
pub extern "C" fn foc_rust_p(kp: f32, error: f32) -> f32 {
    kp * error
}

#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    loop {
        core::hint::spin_loop();
    }
}

#[test]
fn proportional_term() {
    assert_eq!(foc_rust_p(0.5, 10.0), 5.0);
    assert_eq!(foc_rust_p(2.0, -1.5), -3.0);
}
