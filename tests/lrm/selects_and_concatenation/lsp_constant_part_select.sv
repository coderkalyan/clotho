// 11.5.3, 9.2.2.2.1: a part-select with a constant position is static, so the
// other bits of the vector do not wake the block.
module t;
  logic [7:0] v = 8'h00;
  logic [3:0] y;
  int         runs;
  int         prior;
  always_comb begin
    y = v[4 +: 4];
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    v[5] = 1'b1;
    #1 $display("v[5] %b", runs != prior);
    prior = runs;
    v[2] = 1'b1;
    #1 $display("v[2] %b", runs != prior);
  end
endmodule
