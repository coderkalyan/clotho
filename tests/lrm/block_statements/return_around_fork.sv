// A return is legal in a task called from a fork, where it ends only that call,
// and after the fork.
module m;
  task automatic child(int d);
    #d;
    if (d == 2) return;
    $display("%0d: child(%0d)", $time, d);
  endtask
  task automatic parent;
    fork
      child(2);
      child(3);
    join
    $display("%0d: joined", $time);
    return;
  endtask
  initial parent();
endmodule
