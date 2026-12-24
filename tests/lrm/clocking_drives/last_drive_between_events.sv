// 14.16.2: only the last drive counts also when drives are executed between
// clocking events: first two between events, then one between events and one at
// the event. Each time the last value is the one v has, so v never changes.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(v) $display("%0d change to %b", $time, v);
  initial begin
    #7 cb.v <= 1;
    #2 cb.v <= 0;
    #8 cb.v <= 1;
    @(cb);
    cb.v <= 0;
    #1 $display("%0d v=%b", $time, v);
  end
endmodule
