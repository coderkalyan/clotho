// 35.5.1.3: an imported task can never be pure.
module t;
  import "DPI-C" pure task imp_a(input int a);
  initial $display("illegal");
endmodule
