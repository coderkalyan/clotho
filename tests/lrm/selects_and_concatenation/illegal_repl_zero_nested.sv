// 11.4.12.1: the operand of positive size must be in the concatenation that
// directly holds the zero replication; here that one holds nothing else.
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
    r = {{{Z{a}}}, a};
    $display("%b", r);
  end
endmodule
