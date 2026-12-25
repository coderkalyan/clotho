// 35.5.4: the direction of each argument is part of the signature.
module t;
  import "DPI-C" shared = function void imp_a(output int a);
  import "DPI-C" shared = function void imp_b(inout int a);
  initial $display("illegal");
endmodule
