// 14.16: a drive executed between clocking events acts as if executed at the next
// one, also when it has a cycle delay. At 6 the next event is at 15, and two
// cycles after it is 35.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (10) #5 clk = !clk;
  always @(v) $display("%0d v=%b", $time, v);
  initial begin
    @(cb);
    #1 cb.v <= ##2 1;
  end
endmodule
