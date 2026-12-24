// 16.4.1, 16.4.2, 16.4.5: a flush point of a forked process flushes only its own queue, not
// that of its parent, nor that of a process that has ended. All of this is at time 1.
module top;
  bit tick, tock;
  bit seen [1:4];
  task automatic mark(int i);
    seen[i] = 1;
  endtask
  initial begin
    #1;
    a1: assert #0 (0) else mark(1);
    fork
      begin
        a2: assert #0 (0) else mark(2);
        @(tick);
        a3: assert #0 (0) else mark(3);
        a4: assert final (0) else $display("child 1, final: reported");
      end
    join_none
    #0 tick = 1;
    #0;                            // child 1 runs to its end
    fork
      begin
        @(tock);
        a5: assert #0 (0) else mark(4);
      end
    join_none
    #0 tock = 1;
    #1;
    $display("parent, suspended only on #0: %0d", seen[1]);
    $display("child 1, before its event control: %0d", seen[2]);
    $display("child 1, after its event control: %0d", seen[3]);
    $display("child 2, after its event control: %0d", seen[4]);
    $finish;
  end
endmodule
