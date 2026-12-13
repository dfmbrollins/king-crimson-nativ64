//! Capability discovery is safe before any renderer or title initialization.
#![cfg(feature = "larp")]

#[test]
fn probe_reports_the_compiled_policy_without_renderer_setup() {
    let out = std::process::Command::new(env!("CARGO_BIN_EXE_nativ64-run"))
        .args(["--check", "--build-features"])
        .env("NATIV64_D3D12", "invalid")
        .output()
        .unwrap();
    assert!(out.status.success());
    #[cfg(not(feature = "owner-durables"))]
    assert!(out.stdout.is_empty());
    #[cfg(feature = "owner-durables")]
    assert_eq!(out.stdout, b"owner-durables\n");
}

/// The launcher asks before it offers vkx: one line, nothing initialised, no title.
#[test]
fn the_runner_names_its_engines() {
    for args in [&["--check", "--engines"][..], &["--engines"][..]] {
        let out = std::process::Command::new(env!("CARGO_BIN_EXE_nativ64-run"))
            .args(args)
            .env("NATIV64_D3D12", "invalid")
            .output()
            .unwrap();
        assert!(out.status.success(), "{args:?}");
        let want: &[u8] = if cfg!(feature = "vkx") {
            b"engines: larp vkx\n"
        } else {
            b"engines: larp\n"
        };
        assert!(out.stdout.starts_with(want), "{args:?}");
        let capabilities = std::str::from_utf8(&out.stdout[want.len()..]).unwrap();
        if cfg!(feature = "vkx") {
            assert!(capabilities.lines().any(|line| line.starts_with("vkx dlss-nr: ")));
            assert!(capabilities.lines().all(|line| line.starts_with("vkx ")));
        } else {
            assert!(capabilities.is_empty());
        }
        assert!(
            out.stderr.is_empty(),
            "{}",
            String::from_utf8_lossy(&out.stderr)
        );
    }
}
