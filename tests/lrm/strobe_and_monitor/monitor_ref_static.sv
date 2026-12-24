// A ref static argument can be monitored, and stays monitored after the task returns.
module top;
  int a;

  task automatic watch(ref static int r);
    $monitor("r=%0d", r);
  endtask

  initial begin
    watch(a);
    a = 1;
    #10 a = 2;
    #10 $finish;
  end
endmodule
