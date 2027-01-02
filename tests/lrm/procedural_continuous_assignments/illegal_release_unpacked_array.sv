// 6.4, 10.6.2: a release takes the targets a force takes.
module top;
  logic [7:0] m [2];
  initial release m; // illegal
endmodule
