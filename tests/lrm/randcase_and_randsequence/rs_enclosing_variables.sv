// 18.17, 6.21: code blocks work on the variables of the task around the
// randsequence itself, not on copies. A process forked before sees the result.
module top;
  int count;

  task automatic run(ref int r);
    int acc = 0;
    fork
      #10 $display("process: acc=%0d at %0d", acc, $time);
    join_none
    randsequence (main)
      main : b b b ;
      b    : { acc = acc * 2 + 1; r++; } ;
    endsequence
    $display("task: acc=%0d r=%0d", acc, r);
  endtask

  initial
    run(count);
endmodule
