// 14.16: the output skew counts from the clocking event at which the drive takes
// effect. At 7 the drive is too late for the event at 5, although 5 + 3 is still
// to come, and it is not made at 7 + 3.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output #3 v;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(v) $display("%0d v=%b", $time, v);
  initial #7 cb.v <= 1;
endmodule
