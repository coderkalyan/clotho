// Two future functions, not nested, at the second tick of a sequence.
module top;
  bit clk, g, a, b, c;

  global clocking gcb @(posedge g);
  endclocking

  cover property (@(posedge clk) a ##1 ($future_gclk(b) && $rising_gclk(c)))
    $display("matched");

  initial begin
    a = 1;
    #10 clk = 1;              // 10: a=1
    #2 clk = 0; a = 0;
    #3 g = 1;                 // 15: b=0 c=0
    #2 g = 0;
    #3 clk = 1;               // 20: b=0 c=0
    #2 b = 1; c = 1;
    #3 g = 1;                 // 25: b=1 c=1
    #5;
  end
endmodule
