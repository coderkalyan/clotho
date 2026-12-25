// 35.5.4: the pure and context qualifiers are part of the signature.
module t;
  import "DPI-C" shared = function int imp_a(input int a);
  import "DPI-C" pure shared = function int imp_b(input int a);
  initial $display("illegal");
endmodule
