// A nonblocking event control does not block, and updates in the NBA region after the edge.
module t;
  bit clk = 0;
  int q = 1, b = 2;
  initial begin
    q <= @(posedge clk) b;
    $display("next t=%0d", $time);
    b = 3;
  end
  initial begin
    #4 clk = 1;
    #0 $display("inactive q=%0d", q);
    #1 $display("t=5 q=%0d", q);
  end
endmodule
