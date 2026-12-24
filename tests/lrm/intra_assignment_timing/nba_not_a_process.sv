// A pending nonblocking assignment is no child process: not waited for, not disabled.
module t;
  bit clk = 0;
  int q = 1, r = 1;
  initial begin
    q <= @(posedge clk) 2;
    wait fork;
    $display("wait fork t=%0d", $time);
  end
  initial begin
    r <= @(posedge clk) 2;
    disable fork;
  end
  initial begin
    #4 clk = 1;
    #1 $display("q=%0d r=%0d", q, r);
  end
endmodule
