// 35.5.4: the bounds of a packed array are part of the signature, not only its width.
module t;
  import "DPI-C" shared = function void imp_a(input bit [7:0] a);
  import "DPI-C" shared = function void imp_b(input bit [8:1] a);
  initial $display("illegal");
endmodule
