// 14.15, 14.16.1: @ on an inout clockvar watches its sampled value. The drive
// changes the signal at 5; the clocking block samples the new value at 15.
module t;
  bit clk;
  logic a = 0;
  clocking cb @(posedge clk);
    inout a;
  endclocking
  initial repeat (6) #5 clk = !clk;
  initial begin
    @(cb);
    cb.a <= 1;
    @(cb.a);
    $display("%0d", $time);
  end
endmodule
