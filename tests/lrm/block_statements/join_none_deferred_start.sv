// The spawned process starts only when the parent blocks, but in that time step.
// A wait whose condition is already true does not block.
module m;
  int x;
  bit go = 1;
  initial begin
    fork
      x = 1;
    join_none
    $display("%0d after fork: x=%0d", $time, x);
    wait (go);
    $display("%0d after true wait: x=%0d", $time, x);
    wait (x == 1);
    $display("%0d after blocking wait: x=%0d", $time, x);
    // 9.3.2 and 4.4.2.3, by ruling: the spawned process is an Active event, so it
    // runs before the parent resumes from the Inactive region.
    fork
      x = 2;
    join_none
    #0;
    $display("%0d after #0: x=%0d", $time, x);
  end
endmodule
