// 9.4.3, 9.7: wait on a condition over status() ends when the status makes it true,
// although no assignment in the design does so.
module t;
  process a, b, c;

  initial begin
    a = process::self();
    #5;
  end

  always begin
    b = process::self();
    #100;
  end

  initial begin
    c = process::self();
    #20;
  end

  initial begin
    #1;
    wait (a.status() == process::FINISHED);
    $display("finished at %0d", $time);
  end

  initial begin
    #1;
    wait (b.status() == process::KILLED);
    $display("killed at %0d", $time);
  end

  initial begin
    #1;
    wait (c.status() == process::SUSPENDED);
    $display("suspended at %0d", $time);
    wait (c.status() == process::WAITING);
    $display("waiting at %0d", $time);
  end

  initial begin
    #6 b.kill();
    #1 c.suspend();
    #1 c.resume();
    #30 $finish;
  end
endmodule
