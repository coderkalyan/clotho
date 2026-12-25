// 9.4.2 with 6.21: a procedure may wait for a change of an automatic variable,
// and each activation waits for its own.
module top;
  task automatic run(int id, int delay);
    int v = 0;
    fork
      @(v) $display("change in %0d at %0d", id, $time);
      #delay v = 1;
    join
  endtask

  initial run(1, 2);
  initial run(2, 1);
endmodule
