// 6.7.1 b): a net may be a fixed-size unpacked array; its elements are resolved separately.
module top;
  wire [1:0] w [3];
  assign w[0] = 2'b01;
  assign w[0] = 2'b11;
  assign w[1] = 2'b1z;
  assign w[1] = 2'bz0;
  initial #1 $display("%b %b %b", w[0], w[1], w[2]);
endmodule
