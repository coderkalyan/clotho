// An executable's link of a DPI archive takes only the members the design needs
// (CMakeLists.txt, test `exe_dpi_unused_member`).
module t;
  import "DPI-C" function int used();
  initial $display("used: %0d", used());
endmodule
