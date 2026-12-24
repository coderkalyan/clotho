// 9.7, 9.3.2: a process that suspends itself stops there, which lets its child start,
// and goes on, RUNNING, when it is resumed.
module t;
  process p;
  process::state s, seen;

  initial begin
    p = process::self();
    fork
      $display("child started at %0d", $time);
    join_none
    p.suspend();
    s = p.status();
    $display("went on at %0d: %s", $time, s.name());
  end

  initial begin
    #5 seen = p.status();
    $display("before resume: %s", seen.name());
    p.resume();
  end
endmodule
