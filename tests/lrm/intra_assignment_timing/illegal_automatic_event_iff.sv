// An automatic variable in the iff condition is a reference in the event control.
module t;
  bit clk;
  int q;
  task automatic sched(bit en);
    q <= @(posedge clk iff en) 1;
  endtask
endmodule
