// 14.16.2: when two clocking blocks drive one variable in the same time step, the
// drive executed last determines its value, whatever the order of the blocks.
module t;
  bit clk;
  int j, k;
  clocking c1 @(posedge clk);
    output j, k;
  endclocking
  clocking c2 @(posedge clk);
    output j, k;
  endclocking
  initial #5 clk = 1;
  initial begin
    @(posedge clk);
    c2.j <= 2;
    c1.j <= 1;
    c1.k <= 1;
    c2.k <= 2;
    #1;
    $display("c1 last: %0d", j);
    $display("c2 last: %0d", k);
  end
endmodule
