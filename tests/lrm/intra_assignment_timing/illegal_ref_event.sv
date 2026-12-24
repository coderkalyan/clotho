// A ref argument is not allowed where an automatic variable is not.
module t;
  int q;
  task automatic sched(ref logic clk);
    q <= @(posedge clk) 1;
  endtask
endmodule
