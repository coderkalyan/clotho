// 20.11: Lock protects the pass and fail action state of concurrent assertions, on or off, and Unlock
// does not apply the tasks that were ignored.
module top;
  bit clk;
  bit v = 1;
  int pass_n, fail_n, cover_n;

  a1: assert property (@(posedge clk) v) pass_n++;
  a2: assert property (@(posedge clk) !v) else fail_n++;
  c1: cover property (@(posedge clk) v) cover_n++;

  task tick(string what);
    pass_n = 0;
    fail_n = 0;
    cover_n = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: assert pass %0d, assert fail %0d, cover pass %0d",
             what, pass_n, fail_n, cover_n);
  endtask

  initial begin
    $assertcontrol(1);
    $assertpassoff;
    $assertfailoff;
    tick("locked while on");
    $assertcontrol(2);
    tick("unlocked");
    $assertpassoff;
    $assertfailoff;
    tick("off");
    $assertcontrol(1);
    $assertpasson;
    $assertfailon;
    tick("locked while off");
    $assertcontrol(2);
    $assertpasson;
    $assertfailon;
    tick("on");
  end
endmodule
