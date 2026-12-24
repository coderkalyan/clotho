// 14.16: a drive to a net obeys the cycle delay, the skew and the wait for the
// next clocking event as one to a variable does.
module t;
  bit clk;
  wire w;
  clocking cb @(posedge clk);
    output #3 w;
  endclocking
  initial repeat (8) #5 clk = !clk;
  initial #1 forever @(w) $display("%0d w=%b", $time, w);
  initial begin
    @(cb);
    cb.w <= ##1 1;
    #22 cb.w <= 1'bz;
  end
endmodule
