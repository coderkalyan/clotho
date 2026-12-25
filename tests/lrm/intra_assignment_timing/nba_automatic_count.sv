// The repeat count of a nonblocking assignment may be automatic: it is read at once.
module t;
  bit clk = 0;
  int q = 1;
  task automatic sched(int n);
    q <= repeat (n) @(posedge clk) 2;
  endtask
  initial begin
    sched(2);
    #1 clk = 1;
    #1 $display("edge 1 q=%0d", q);
    clk = 0;
    #1 clk = 1;
    #1 $display("edge 2 q=%0d", q);
  end
endmodule
