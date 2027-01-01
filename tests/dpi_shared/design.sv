// C in a shared library calls the svdpi.h functions (LRM H.12.2, H.9.3), itself and
// through a library it depends on, which the link of an executable does not read. The
// library is a --dpi-lib, or one that a --dpi-lib object loads (CMakeLists.txt, tests
// `dpi_shared_*` and `exe_dpi_svdpi*`).
module t;
  import "DPI-C" function int cnt(input int a[]);
  import "DPI-C" function int high(input int a[]);
  import "DPI-C" context function string here();
  int a[4];
  initial $display("dpi shared: %0d %0d %s", cnt(a), high(a), here());
endmodule
