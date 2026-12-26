// libcrv and a C++ DPI object that unwinds through a destructor, in one executable
// (CMakeLists.txt, test `exe_crv_cxx`).
module top;
    import "DPI-C" function int c_crv_check();
    import "DPI-C" function int c_cxx_throw();

    initial begin
        if (c_crv_check() != 0)
            $fatal(1, "crv: check failed");
        if (c_cxx_throw() != 0)
            $fatal(1, "cxx: throw failed");
        $display("cxx: ok");
    end
endmodule
