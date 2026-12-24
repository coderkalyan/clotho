// The global clocking past functions need a global clocking declaration.
module top;
  bit clk;
  int v;

  cover property (@(posedge clk) $past_gclk(v) == 1)
    $display("holds");

  initial begin
    v = 1;
    #10 clk = 1;
    #5;
  end
endmodule
