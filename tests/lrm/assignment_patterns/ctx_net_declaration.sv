// 10.8, 10.3.1: a net declaration assignment is a continuous assignment and takes a pattern.
module top;
  logic [7:0] a = 1, b = 2;
  wire logic [7:0] w [2] = '{a, b};
  initial begin
    #1 $display("%0d %0d", w[0], w[1]);
    a = 4;
    #1 $display("%0d %0d", w[0], w[1]);
  end
endmodule
