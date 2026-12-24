// The argument of a static task is a static variable and can be monitored after the task returns.
module top;
  task watch(input int n);
    $monitor("n=%0d", n);
  endtask

  initial begin
    watch(1);
    #10 watch.n = 2;
    #10 $finish;
  end
endmodule
