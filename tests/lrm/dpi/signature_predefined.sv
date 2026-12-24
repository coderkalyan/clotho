// 35.5.4, H.7.4: int and bit signed [31:0] are different argument types here.
module t;
  import "DPI-C" shared = function void imp_a(input int a);
  import "DPI-C" shared = function void imp_b(input bit signed [31:0] a);
  initial $display("illegal");
endmodule
