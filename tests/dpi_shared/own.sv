// The design of tests/dpi_shared/own.c (CMakeLists.txt, tests `*_own_name*`).
module t;
  import "DPI-C" function int own_add(input int a);
  initial $display("own: %0d", own_add(5));
endmodule
