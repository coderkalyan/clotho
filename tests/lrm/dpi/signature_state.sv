// 35.5.4: argument types that differ only in 2-state and 4-state are different types.
module t;
  import "DPI-C" shared = function void imp_a(input int a);
  import "DPI-C" shared = function void imp_b(input integer a);
  initial $display("illegal");
endmodule
