// Overlapping executions of one statement each count their own two edges.
module t;
  bit clk = 0;
  int d = 0, q = 0;
  always @(posedge clk) q <= repeat (2) @(posedge clk) d;
  initial
    for (int n = 1; n <= 5; n++) begin
      d = n;
      #1 clk = 1;
      #1 $display("edge %0d q=%0d", n, q);
      clk = 0;
      #1;
    end
endmodule
