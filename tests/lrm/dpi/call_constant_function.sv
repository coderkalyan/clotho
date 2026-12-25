// 13.4.3: an imported function is not a constant function, not even a pure one.
module t;
  import "DPI-C" pure function int imp_add(input int a, input int b);
  localparam int P = imp_add(1, 2);
  initial $display("illegal");
endmodule
