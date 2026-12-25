// The global clocking future functions need a global clocking declaration.
module top;
  bit clk, v, ok;

  assert property (@(posedge clk) $rising_gclk(v) |=> ok)
    else $display("failed at %0d", $time);

  initial begin
    #10 clk = 1;
    #5;
  end
endmodule
