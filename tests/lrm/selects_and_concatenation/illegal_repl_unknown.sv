// 11.4.12.1: the multiplier must not be x. It does not count as zero, which
// would be legal beside an operand of positive size.
module t;
  localparam int N = 2;
  localparam int Z = 0;
  localparam int M = -1;
  int         n = 2;
  logic [1:0] a = 2'b10;
  logic [7:0] r;
  initial begin
    r = {a, {1'bx{a}}};
    $display("%b", r);
    r = {{Z{a}}, a};
    $display("%b", r);
  end
endmodule
