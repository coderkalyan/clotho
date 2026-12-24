// 6.9.1: a bound shall be constant.
module top;
  int n = 3;
  logic [n:0] v;
  initial $display("not reached");
endmodule
