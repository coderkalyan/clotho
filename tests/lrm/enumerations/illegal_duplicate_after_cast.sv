// 6.19: uniqueness is that of the values after the cast to the base type (both are -1).
module top;
  enum bit signed [3:0] {A = -1, B = 4'hF} v;
  initial $display("done");
endmodule
