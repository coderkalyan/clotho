// 16.14.6.3: a change from the Reactive region comes too late to flush the failing instance, and
// the instance it queues is evaluated in the same time step.
module t;
  bit clk;
  bit ok = 1;
  int foo, bar;
  always @(foo or bar)
    assert property (@(posedge clk) const'(foo) == const'(bar)) $display("pass at %0d", $time);
    else $display("fail at %0d", $time);
  assert property (@(posedge clk) ok) foo = bar; else $display("fail");
  initial begin
    #10 bar = 1; clk = 1;
    #5 clk = 0;
    #5 $finish;
  end
endmodule
