// 11.4.12.1: a replication with a multiplier of zero must stand inside a
// concatenation.
module t;
  localparam int N = 2;
  localparam int Z = 0;
  localparam int M = -1;
  int         n = 2;
  logic [1:0] a = 2'b10;
  logic [7:0] r;
  initial begin
    r = {a, {N{a}}};
    $display("%b", r);
    r = {Z{a}};
    $display("%b", r);
  end
endmodule
