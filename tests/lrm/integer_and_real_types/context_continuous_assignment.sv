// 10.8: a continuous assignment converts to the type of its target.
module top;
  real        r;
  logic [3:0] v;
  int         i;
  bit   [3:0] b;
  assign i = r;
  assign b = v;
  initial begin
    r = 2.5;
    v = 4'b1x0z;
    #1 $display("%0d %b", i, b);
    r = -2.5;
    v = 4'bz1x1;
    #1 $display("%0d %b", i, b);
  end
endmodule
