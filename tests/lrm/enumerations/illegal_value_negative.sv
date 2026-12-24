// 6.19: for an unsigned base -1 is an error: the cast discards ones, though all are alike.
module top;
  enum bit [1:0] {A, B = -1} v;
  initial $display("done");
endmodule
