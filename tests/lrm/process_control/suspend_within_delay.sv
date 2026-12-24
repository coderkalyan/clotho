// 9.7: a process resumed before its delay expires waits for the original expiry, once.
// The resume() at 8 finds it WAITING and has no effect, and the next delay is whole.
module t;
  process p;
  process::state s;

  initial begin
    p = process::self();
    #10 $display("first delay over at %0d", $time);
    #10 $display("second delay over at %0d", $time);
  end

  initial begin
    #3 p.suspend();
    s = p.status();
    $display("after suspend: %s", s.name());
    #3 p.resume();
    s = p.status();
    $display("after resume: %s", s.name());
    #2 p.resume();
  end
endmodule
