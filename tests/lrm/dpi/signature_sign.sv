// 35.5.4: argument types that differ only in signedness are different types.
module t;
  import "DPI-C" shared = function void imp_a(input bit signed [15:0] a);
  import "DPI-C" shared = function void imp_b(input bit [15:0] a);
  initial $display("illegal");
endmodule
