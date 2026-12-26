// libcrv in an executable (CMakeLists.txt, test `exe_crv`): the import's C side
// solves constraints and provokes a panic inside the library.
module top;
    import "DPI-C" function int c_crv_check();

    initial begin
        if (c_crv_check() != 0)
            $fatal(1, "crv: check %0d failed", c_crv_check());
        $display("crv: ok");
    end
endmodule
