// 14.11: a cycle delay whose count turns out to be 0 at run time follows the rules
// of ##0, both as a statement and in a drive.
module t;
  bit clk, a, v;
  int n = 0;
  default clocking cb @(posedge clk);
    output a, v;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(a) $display("%0d drive at the event: a=%b", $time, a);
  always @(v) $display("%0d drive between events: v=%b", $time, v);
  initial begin
    @(cb);
    cb.a <= ##n 1;
    ##n;
    $display("%0d statement after the event", $time);
    #2 ##n;
    $display("%0d statement between events", $time);
  end
  initial #7 cb.v <= ##n 1;
endmodule
