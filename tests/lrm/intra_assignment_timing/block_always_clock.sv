// An intra-assignment delay is the only timing control an always procedure needs.
module t;
  bit clk = 0;
  always clk = #5 ~clk;
  always @(clk) $display("t=%0d clk=%b", $time, clk);
  initial #18 $finish;
endmodule
