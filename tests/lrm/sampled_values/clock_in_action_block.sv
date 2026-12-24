// In an action block the clock is the leading clock of the assertion, not its last
// clock or the default clocking.
module top;
  bit a, b, d, go, ok;
  int v;

  default clocking cb @(posedge d);
  endclocking

  assert property (@(posedge a) go |=> @(posedge b) ok)
    else $display("%0d: past=%0d two back=%0d", $time, $past(v), $past(v, 2));

  initial begin
    v = 1;
    #5 a = 1;                 // 5: v=1 go=0
    #2 a = 0; go = 1; v = 2;
    #3 b = 1;                 // 10: v=2
    #2 b = 0; v = 3;
    #3 a = 1;                 // 15: v=3 go=1
    #2 v = 4;
    #3 d = 1;                 // 20: v=4
    #2 v = 5;
    #3 b = 1;                 // 25: v=5
    #5;
  end
endmodule
