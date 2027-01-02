// The source reads the variable itself. The change that the release makes is an
// operand change, so this clock toggles every 5 from the release onward.
module top;
  logic clk;
  assign #5 clk = ~clk;
  always @(clk) $display("%0d clk=%b", $time, clk);
  initial begin
    #10 force clk = 0;
    #22 release clk;
    #13 $finish;
  end
endmodule
