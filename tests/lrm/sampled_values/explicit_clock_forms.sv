// The clocking event argument may be any clocking event. The assertions have one tick,
// after all the others.
module top;
  bit check, s, a, b, c;
  event e;
  int v;
  bit change_ok, or_ok, event_ok, block_ok;

  clocking cb @(posedge c);
  endclocking

  cover property (@(posedge check) $past(v,,, @s) == 2) change_ok = 1;
  cover property (@(posedge check) $past(v,,, @(posedge a or posedge b)) == 4) or_ok = 1;
  cover property (@(posedge check) $past(v,,, @e) == 5) event_ok = 1;
  cover property (@(posedge check) $past(v,,, @cb) == 6) block_ok = 1;

  initial begin
    v = 1;
    #10 s = 1;
    #1 v = 2;
    #9 s = 0;
    #1 v = 3;
    #9 a = 1;
    #1 v = 4;
    #9 b = 1;
    #1 v = 5;
    #9 -> e;
    #1 v = 6;
    #9 c = 1;
    #1 v = 7;
    #9 check = 1;
    #5;
    $display("any change: holds=%b", change_ok);
    $display("either edge: holds=%b", or_ok);
    $display("named event: holds=%b", event_ok);
    $display("clocking block: holds=%b", block_ok);
  end
endmodule
