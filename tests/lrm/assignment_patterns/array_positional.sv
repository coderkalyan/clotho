// 10.9.1: expressions match elements one for one, from the left bound to the right bound.
module top;
  int down [3:0] = '{1, 2, 3, 4};
  int up [1:3] = '{5, 6, 7};
  initial begin
    $display("down[3]=%0d down[2]=%0d down[1]=%0d down[0]=%0d", down[3], down[2], down[1], down[0]);
    $display("up[1]=%0d up[2]=%0d up[3]=%0d", up[1], up[2], up[3]);
  end
endmodule
