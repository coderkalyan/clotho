// 11.5.3, 9.2.2.2.1: a hierarchical reference is a static prefix, so that of
// h.m[1][i] is h.m[1].
module holder;
  logic [7:0] m [0:1][0:1];
endmodule

module t;
  holder h();
  int         i = 0;
  logic [7:0] y;
  int         runs;
  int         prior;
  always_comb begin
    y = h.m[1][i];
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    h.m[1][1] = 8'h01;
    #1 $display("h.m[1][1] %b", runs != prior);
    prior = runs;
    h.m[0][0] = 8'h02;
    #1 $display("h.m[0][0] %b", runs != prior);
  end
endmodule
