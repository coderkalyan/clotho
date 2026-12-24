// A future function shall not be used in an assertion with a sequence match item.
module top;
  bit clk, g, a, b, c;

  global clocking gcb @(posedge g);
  endclocking

  cover property (@(posedge clk) (a, $display("a")) ##1 ($future_gclk(b) && $rising_gclk(c)))
    $display("matched");

  initial begin
    a = 1;
    #10 clk = 1;
    #2 clk = 0;
    #8 clk = 1;
    #5 g = 1;
    #5;
  end
endmodule
