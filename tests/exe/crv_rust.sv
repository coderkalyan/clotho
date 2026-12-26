// libcrv and a Rust static library as DPI library, in one executable (CMakeLists.txt,
// test `exe_crv_rust`).
module top;
    import "DPI-C" function int c_crv_check();
    import "DPI-C" function int c_rust_check();

    initial begin
        if (c_crv_check() != 0)
            $fatal(1, "crv: check failed");
        if (c_rust_check() != 0)
            $fatal(1, "rust: check failed");
        $display("rust: ok");
    end
endmodule
