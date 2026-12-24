// 16.4.1, 16.4.2: the queue belongs to the process, so an event control or wait statement
// inside a called task flushes what the process has queued, at any call depth and in
// functions too. A subroutine call is not a flush point.
module top;
  bit tick, go;
  bit seen [1:8];
  function automatic void mark(int i);
    seen[i] = 1;
  endfunction

  task automatic inner();
    @(tick);
  endtask
  task automatic outer();
    a2: assert #0 (0) else mark(2);
    inner();
  endtask
  task automatic zero_delay();
    #0;
  endtask
  task automatic waits();
    wait (go);
  endtask
  function automatic void check(int i);
    f1: assert #0 (0) else mark(i);
  endfunction

  class Base;
    virtual task run();
    endtask
  endclass
  class Waits extends Base;
    virtual task run();
      @(tick);
    endtask
  endclass
  Waits w = new;
  Base b;

  initial begin
    #1 tick <= 1;
    go <= 1;
  end
  initial begin
    #1;
    a1: assert #0 (0) else mark(1);
    outer();
    a3: assert #0 (0) else mark(3);
  end
  initial begin
    b = w;
    #1;
    a4: assert #0 (0) else mark(4);
    b.run();
  end
  initial begin
    #1;
    a5: assert #0 (0) else mark(5);
    zero_delay();
  end
  initial begin
    #1;
    a6: assert #0 (0) else mark(6);
    waits();
  end
  initial begin
    #1;
    check(7);
    @(tick);
  end
  initial begin
    #1;
    check(8);
    #0;
  end
  initial begin
    #2;
    $display("queued before the call: %0d", seen[1]);
    $display("queued in the task before the nested call: %0d", seen[2]);
    $display("queued after the return: %0d", seen[3]);
    $display("queued before a virtual task that waits: %0d", seen[4]);
    $display("queued before a task with only #0: %0d", seen[5]);
    $display("queued before a task with a wait statement: %0d", seen[6]);
    $display("queued in a function, then an event control: %0d", seen[7]);
    $display("queued in a function, then only #0: %0d", seen[8]);
    $finish;
  end
endmodule
