// 35.5.4: one name cannot be imported twice into a scope, even with the same signature.
module t;
  import "DPI-C" function void imp_a(input int a);
  import "DPI-C" function void imp_a(input int a);
  initial $display("illegal");
endmodule
