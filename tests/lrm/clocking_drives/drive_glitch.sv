// 14.16.2: a second drive in the same time step, executed after the Re-NBA region
// has run once, is made in the next iteration of that step: a glitches.
module t;
  bit clk;
  bit a = 1;
  clocking cb @(posedge clk);
    output a;
  endclocking
  initial repeat (4) #5 clk = !clk;
  always @(a) $display("%0d a=%b", $time, a);
  initial begin
    @(cb);
    cb.a <= 0;
    @(a);
    cb.a <= 1;
  end
endmodule
