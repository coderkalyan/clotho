// 28.3.6: bidirectional terminals of an array are split among the instances like any other.
module top;
  wire [3:0] a, b;
  assign a[3:2] = 2'b01;
  assign b[1:0] = 2'b10;
  tran t [3:0] (a, b);
  initial #1 $display("%b %b", a, b);
endmodule
