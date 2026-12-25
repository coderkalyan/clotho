// 6.8, footnote 14: automatic is illegal outside a procedural context.
module top;
  automatic int v;
  initial $display("not reached");
endmodule
