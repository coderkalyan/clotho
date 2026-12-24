// 28.3.5: a range has abs(lhi-rhi)+1 instances for any constant bounds, and one if they are equal.
module top;
  parameter N = 2;
  logic i1 = 1'b1;
  logic [3:0] i4 = 4'b1010;
  logic [2:0] i3 = 3'b110;
  logic [1:0] i2 = 2'b01;
  wire o1;
  wire [3:0] o4;
  wire [2:0] o3;
  wire [1:0] o2;
  buf equal    [5:5]   (o1, i1);
  buf nonzero  [4:7]   (o4, i4);
  buf negative [-1:1]  (o3, i3);
  buf param    [N-1:0] (o2, i2);
  initial #1 $display("%b %b %b %b", o1, o4, o3, o2);
endmodule
