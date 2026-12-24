// 16.4.2, 9.4.3, 9.6.1, 15.5.4: resuming from any of the three wait statements, after it
// suspended the process, is a flush point.
module top;
  bit ready;
  event e1, e2;
  bit seen [1:3], resumed [1:3];
  task automatic mark(int i);
    seen[i] = 1;
  endtask
  initial begin
    #1;
    a1: assert #0 (0) else mark(1);
    ready <= 1;
    wait (ready);
    resumed[1] = 1;
  end
  initial begin
    #1;
    a2: assert #0 (0) else mark(2);
    fork
      #0;
    join_none
    wait fork;
    resumed[2] = 1;
  end
  initial begin
    #1;
    a3: assert #0 (0) else mark(3);
    wait_order (e1, e2);
    resumed[3] = 1;
  end
  initial begin
    #1;
    #0 -> e1;
    #0 -> e2;
  end
  initial begin
    #2;
    $display("wait (expression): resumed %0d, reported %0d", resumed[1], seen[1]);
    $display("wait fork: resumed %0d, reported %0d", resumed[2], seen[2]);
    $display("wait_order: resumed %0d, reported %0d", resumed[3], seen[3]);
    $finish;
  end
endmodule
