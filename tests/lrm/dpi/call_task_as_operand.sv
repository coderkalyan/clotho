// 35.2.1: an imported task has no value in SystemVerilog, though it returns int in C.
module t;
  import "DPI-C" task imp_a(input int a);
  int r;
  initial r = imp_a(1);
endmodule
