// 13.3, 9.3.2, 23.6: processes forked in a task, and the tasks they call, work on the
// instance the task was called in. No two processes add at the same time.
module worker(input var int k);
  int total, result;

  task automatic add(int v);
    #(v) total += v * k;
  endtask

  task automatic run(output int r);
    fork
      add(1);
      add(2);
      begin
        #5 add(3);
      end
    join_none
    #10;
    r = total;
  endtask

  initial begin
    #1;
    #(k);
    run(result);
    $display("%0d: %0d", k, result);
  end
endmodule

module top;
  worker a(.k(1));
  worker b(.k(10));
endmodule
