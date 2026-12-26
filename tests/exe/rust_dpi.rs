// A Rust static library as DPI library, next to libcrv (CMakeLists.txt, test
// `exe_crv_rust`). It has its own copy of Rust's runtime, which unwinds a panic
// through catch_unwind.

#[no_mangle]
pub extern "C" fn c_rust_check() -> i32 {
    std::panic::set_hook(Box::new(|_| {}));
    let sum: i32 = (0..4).sum();
    let caught = std::panic::catch_unwind(|| panic!("caught")).is_err();
    if sum == 6 && caught { 0 } else { 1 }
}
