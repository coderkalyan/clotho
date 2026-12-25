// An automatic index into a static signal is still a reference in the event control.
module t;
  bit [1:0] clk;
  int q;
  task automatic sched(int i);
    q <= @(posedge clk[i]) 1;
  endtask
endmodule
