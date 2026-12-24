// 11.5.3, 9.2.2.2.1: the longest static prefix of m[1][i] is m[1]. Any element
// of m[1] wakes the block, even one that i does not select; m[2] does not.
module t;
  logic [7:0] m [5:1][5:1];
  int         i = 1;
  logic [7:0] y;
  int         runs;
  int         prior;
  always_comb begin
    y = m[1][i];
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    m[1][3] = 8'h01;
    #1 $display("m[1][3] %b", runs != prior);
    prior = runs;
    m[2][1] = 8'h02;
    #1 $display("m[2][1] %b", runs != prior);
  end
endmodule
