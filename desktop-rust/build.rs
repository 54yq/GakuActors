use std::{env,path::PathBuf,process::Command};
fn main() {
    // Same HCA decoder as the bundled vgmstream, with no intermediate files.
    println!("cargo:rerun-if-changed=../vendor/clhca");
    cc::Build::new().file("../vendor/clhca/clhca.c").opt_level(2)
        .flag_if_supported("/std:c11").warnings(false).compile("clhca");
    println!("cargo:rustc-env=SLINT_STYLE=fluent-dark");
    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-changed=app-icon.rc");
    println!("cargo:rerun-if-changed=../GakuActors.ico");
    if env::var("CARGO_CFG_TARGET_OS").as_deref()==Ok("windows") && env::var("CARGO_CFG_TARGET_ENV").as_deref()==Ok("msvc") {
        let out_dir=PathBuf::from(env::var_os("OUT_DIR").expect("OUT_DIR missing"));
        let output=out_dir.join("gakuactors-icon.res");
        let version=env::var("CARGO_PKG_VERSION").expect("Cargo package version missing");
        let major=env::var("CARGO_PKG_VERSION_MAJOR").unwrap();
        let minor=env::var("CARGO_PKG_VERSION_MINOR").unwrap();
        let patch=env::var("CARGO_PKG_VERSION_PATCH").unwrap();
        std::fs::write(out_dir.join("GakuActorsVersion.rc.h"), format!(
            "#define GAKUACTORS_VERSION_NUMERIC {major},{minor},{patch},0\n#define GAKUACTORS_VERSION_STRING \"{version}\"\n"
        )).expect("Cannot write Windows version resource header");
        let rc=env::var_os("GAKUACTORS_RC").unwrap_or_else(||"rc.exe".into());
        let status=Command::new(rc).arg("/nologo").arg("/i").arg(&out_dir).arg(format!("/fo{}",output.display())).arg("app-icon.rc").status().expect("Windows resource compiler rc.exe is required to embed the application icon");
        assert!(status.success(),"Windows icon resource compilation failed");
        println!("cargo:rustc-link-arg={}",output.display());
    }
}
