// 11.5.3, 9.2.2.2.1: the longest static prefix of m[i][1] is m; a constant
// index after a variable one does not narrow it.
module t;
  logic [7:0] m [5:1][5:1];
  int         i = 1;
  logic [7:0] y;
  int         runs;
  int         prior;
  always_comb begin
    y = m[i][1];
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    m[3][4] = 8'h01;
    #1 $display("m[3][4] %b", runs != prior);
  end
endmodule
