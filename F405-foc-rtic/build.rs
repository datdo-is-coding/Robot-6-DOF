use std::env;
use std::path::{Path, PathBuf};

fn find_arm_gcc() -> PathBuf {
    if let Ok(home) = env::var("HOME") {
        let p = Path::new(&home).join("tools/stm32-devkit/toolchain/bin/arm-none-eabi-gcc");
        if p.is_file() {
            return p;
        }
    }
    PathBuf::from("arm-none-eabi-gcc")
}

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let target = env::var("TARGET").unwrap();
    let app_user = manifest_dir.join("../F405-foc/App_User");

    println!("cargo:rerun-if-changed=memory.x");
    println!("cargo:rerun-if-changed=c_bridge/foc_c_bridge.h");
    println!("cargo:rerun-if-changed=c_bridge/foc_c_bridge.c");
    println!("cargo:rerun-if-changed=build.rs");

    if target.starts_with("thumbv7em") {
        println!("cargo:rustc-link-search={}", manifest_dir.display());
    }

    // Only compile the embedded C legacy library for the ARM target.
    // Host `cargo test --lib --target x86_64-unknown-linux-gnu` stays fast and pure Rust.
    if !target.starts_with("thumbv7em") {
        return;
    }

    let c_sources = [
        "FOC_math.c",
        "lpf.c",
        "pll_filter.c",
        "pll.c",
        "pid_utils.c",
        "motor.c",
        "impedance_control.c",
        "trajectory.c",
        "sliding_mode_observer.c",
        "hfi_sdft.c",
        "hfi_lpf.c",
        "FOC_utils.c",
        "self_commissioning.c",
        "storage.c",
    ];

    let mut build = cc::Build::new();
    build
        .compiler(find_arm_gcc())
        .std("gnu11")
        .opt_level(2)
        .flag("-mcpu=cortex-m4")
        .flag("-mthumb")
        .flag("-mfpu=fpv4-sp-d16")
        .flag("-mfloat-abi=hard")
        .flag("-ffunction-sections")
        .flag("-fdata-sections")
        .flag("-fno-builtin")
        .warnings(false)
        .include(&app_user)
        .include(manifest_dir.join("c_bridge"))
        .file(manifest_dir.join("c_bridge/foc_c_bridge.c"));

    for src in &c_sources {
        let full = app_user.join(src);
        println!("cargo:rerun-if-changed={}", full.display());
        build.file(full);
    }

    build.compile("foc_legacy_c");
}
