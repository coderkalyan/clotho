// 16.4.4: disabling a task or a block that is not outermost does not flush reports, whether
// the process does it itself or another one does it while the block or task is suspended.
module top;
  bit seen [1:4], after [1:4];
  task automatic mark(int i);
    seen[i] = 1;
  endtask
  task self_task();
    a2: assert #0 (0) else mark(2);
    disable self_task;
  endtask
  task other_task();
    a4: assert #0 (0) else mark(4);
    #5;
  endtask

  initial begin : p1
    #1;
    begin : inner
      a1: assert #0 (0) else mark(1);
      disable inner;
    end
    after[1] = 1;
  end
  initial begin : p2
    #1 self_task();
    after[2] = 1;
  end
  initial begin : p3
    #1;
    begin : inner
      a3: assert #0 (0) else mark(3);
      #5;
    end
    after[3] = 1;
  end
  initial begin : p4
    #1 other_task();
    after[4] = 1;
  end
  initial begin
    #1;
    #0;
    disable p3.inner;
    disable other_task;
  end
  initial begin
    #2;
    $display("block, by itself: continued %0d, reported %0d", after[1], seen[1]);
    $display("task, by itself: continued %0d, reported %0d", after[2], seen[2]);
    $display("block, by another process: continued %0d, reported %0d", after[3], seen[3]);
    $display("task, by another process: continued %0d, reported %0d", after[4], seen[4]);
    $finish;
  end
endmodule
