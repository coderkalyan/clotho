// 11.5.3, 9.2.2.2.1: with a variable position the longest static prefix is the
// whole vector, so a bit outside the current part wakes the block.
module t;
  logic [7:0] v = 8'h00;
  int         i = 0;
  logic [1:0] y;
  int         runs;
  int         prior;
  always_comb begin
    y = v[i +: 2];
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    v[7] = 1'b1;
    #1 $display("v[7] %b", runs != prior);
  end
endmodule
