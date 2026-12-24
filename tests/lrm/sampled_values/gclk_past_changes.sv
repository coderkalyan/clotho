// $rose_gclk, $fell_gclk, $stable_gclk and $changed_gclk compare with the value at the
// last tick of the global clock, not of the clock of the assertion. Bit n of a result is
// set if the function was true at tick n of clk.
module top;
  bit clk, g;
  int v;
  int n = 1;
  bit [1:3] rose, fell, stable, changed;

  global clocking gcb @(posedge g);
  endclocking

  cover property (@(posedge clk) $rose_gclk(v)) rose[n] = 1;
  cover property (@(posedge clk) $fell_gclk(v)) fell[n] = 1;
  cover property (@(posedge clk) $stable_gclk(v)) stable[n] = 1;
  cover property (@(posedge clk) $changed_gclk(v)) changed[n] = 1;

  initial begin
    v = 1;
    #10 g = 1;                // 10: v=1
    #2 g = 0; v = 2;
    #3 clk = 1;               // 15: tick 1, v=2
    #2 clk = 0; n = 2; v = 4;
    #3 g = 1;                 // 20: v=4
    #2 g = 0; v = 5;
    #3 clk = 1;               // 25: tick 2, v=5
    #2 clk = 0; n = 3; v = 6;
    #3 g = 1;                 // 30: v=6
    #2 g = 0;
    #3 clk = 1;               // 35: tick 3, v=6
    #5;
    $display("$rose_gclk at ticks %b", rose);
    $display("$fell_gclk at ticks %b", fell);
    $display("$stable_gclk at ticks %b", stable);
    $display("$changed_gclk at ticks %b", changed);
  end
endmodule
