// A global clocking future function shall not be used in procedural code.
module top;
  bit clk, g;
  int v;

  global clocking gcb @(posedge g);
  endclocking

  always @(posedge clk) begin
    $display("%0d: future=%0d", $time, $future_gclk(v));
  end

  initial begin
    v = 1;
    #10 g = 1;
    #5 clk = 1;
    #5;
  end
endmodule
