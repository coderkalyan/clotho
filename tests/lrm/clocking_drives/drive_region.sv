// 14.16: a drive with zero skew updates the signal in the Re-NBA region, after
// the NBA region and after the clocking block event of the Observed region.
module t;
  bit clk, v, n;
  clocking cb @(posedge clk);
    output v;
  endclocking
  always @(n) $display("nonblocking assignment");
  always @(cb) $display("clocking block event");
  always @(v) $display("drive");
  initial begin
    @(posedge clk);
    cb.v <= 1;
    n <= 1;
  end
  initial #5 clk = 1;
endmodule
