// 16.4.2, 16.4.4: disabling a block or task flushes the queue of each process that lies
// wholly inside it, but not of a process that is only partly inside.
module top;
  bit seen [1:5];
  task automatic mark(int i);
    seen[i] = 1;
  endtask
  task run();
    fork
      begin
        a5: assert #0 (0) else mark(5);
        #5;
      end
    join
  endtask

  initial begin : p1
    #1;
    fork
      begin : c
        a1: assert #0 (0) else mark(1);
        #5;
      end
    join
  end
  initial begin : p2
    #1;
    fork
      begin
        a2: assert #0 (0) else mark(2);
        #5;
      end
    join
  end
  initial begin : p3
    #1;
    begin : inner
      a3: assert #0 (0) else mark(3);
      fork
        begin
          a4: assert #0 (0) else mark(4);
          #5;
        end
      join
    end
  end
  initial begin : p4
    #1 run();
  end
  initial begin
    #1;
    #0;
    disable p1.c;
    disable p2;
    disable p3.inner;
    disable run;
  end
  initial begin
    #2;
    $display("child, its own block disabled: %0d", seen[1]);
    $display("child, parent's outermost block disabled: %0d", seen[2]);
    $display("parent, its inner block disabled: %0d", seen[3]);
    $display("child, parent's inner block disabled: %0d", seen[4]);
    $display("child, task that forked it disabled: %0d", seen[5]);
    $finish;
  end
endmodule
