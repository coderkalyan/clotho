// 6.19, 6.19.2: the increment within a range of names may not pass the maximum value either.
module top;
  enum bit [1:0] {A[3] = 2} v;
  initial $display("done");
endmodule
