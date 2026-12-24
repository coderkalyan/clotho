// Updates released by one edge are made in the order the statements executed.
module t;
  bit clk = 0;
  int q = 0;
  initial begin
    q <= @(posedge clk) 1;
    q <= @(posedge clk) 2;
    q <= @(posedge clk) 3;
    #2 clk = 1;
    #1 $display("q=%0d", q);
  end
endmodule
