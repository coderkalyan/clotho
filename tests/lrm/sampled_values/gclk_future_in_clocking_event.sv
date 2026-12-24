// A global clocking future function shall not be used in a clocking event.
module top;
  bit clk, g, r, ok;

  global clocking gcb @(posedge g);
  endclocking

  assert property (@(posedge clk iff $rising_gclk(r)) ok)
    $display("pass at %0d", $time);
    else $display("fail at %0d", $time);

  initial begin
    #10 clk = 1;
    #5 r = 1;
    #5 g = 1;
    #5;
  end
endmodule
