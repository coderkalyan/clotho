// A value change function in the clock expression of an assertion uses its explicit
// clock, not the clock it is part of.
module top;
  bit clk, f, en;
  bit go = 1;

  default clocking cb @(posedge clk);
  endclocking

  cover property (@(posedge clk iff $rose(en, @(posedge f))) go)
    $display("tick at %0d", $time);

  initial begin
    #5 f = 1;                 // 5: en=0
    #5 f = 0; clk = 1;        // 10: en=0
    #5 clk = 0; en = 1;       // 15
    #5 clk = 1;               // 20: en=1
    #5 clk = 0; f = 1;        // 25: en=1
    #5 f = 0; clk = 1;        // 30: en=1
    #2 en = 0;                // 32
    #3 clk = 0;               // 35
    #5 clk = 1;               // 40: en=0
    #2 en = 1;                // 42
    #3 clk = 0; f = 1;        // 45: en=1
    #5 clk = 1;               // 50: en=1
    #5;
  end
endmodule
