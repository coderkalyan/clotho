// 35.5.4: an import task and an import function of one c_identifier conflict.
module t;
  import "DPI-C" shared = task imp_a(input int a);
  import "DPI-C" shared = function int imp_b(input int a);
  initial $display("illegal");
endmodule
