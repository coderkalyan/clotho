// 35.5.4: the bounds of an unpacked array are part of the signature, not only its size.
module t;
  import "DPI-C" shared = function void imp_a(input int a [0:3]);
  import "DPI-C" shared = function void imp_b(input int a [1:4]);
  initial $display("illegal");
endmodule
