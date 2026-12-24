// 11.5.3, 9.2.2.2.1: a parameter is a constant expression, so the longest
// static prefix of m[p][1] is all of it and only that word wakes the block.
module t;
  localparam p = 4;
  logic [7:0] m [5:1][5:1];
  logic [7:0] y;
  int         runs;
  int         prior;
  always_comb begin
    y = m[p][1];
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    m[4][1] = 8'h01;
    #1 $display("m[4][1] %b", runs != prior);
    prior = runs;
    m[4][2] = 8'h02;
    #1 $display("m[4][2] %b", runs != prior);
  end
endmodule
