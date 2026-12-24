// A global clocking past function may be used in procedural code, and uses the global
// clock there, not the clock inferred for the procedure.
module top;
  bit clk, g;
  int v;

  global clocking gcb @(posedge g);
  endclocking

  always @(posedge clk) begin
    $display("%0d: past=%0d", $time, $past_gclk(v));
  end

  initial begin
    v = 1;
    #10 g = 1;                // 10: v=1
    #2 g = 0; v = 2;
    #3 clk = 1;               // 15: v=2
    #2 clk = 0; v = 3;
    #3 g = 1;                 // 20: v=3
    #2 g = 0; v = 4;
    #3 clk = 1;               // 25: v=4
    #5;
  end
endmodule
