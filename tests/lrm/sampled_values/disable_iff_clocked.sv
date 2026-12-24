// A value change function in a disable condition uses its explicit clock, not the
// clock of the assertion.
module top;
  bit clk, f, rst, ok;

  default clocking cb @(posedge clk);
  endclocking

  assert property (disable iff ($rose(rst, @(posedge f))) ok)
    else $display("checked at %0d", $time);

  initial begin
    #5 f = 1;                 // 5: rst=0
    #5 f = 0; clk = 1;        // 10: rst=0
    #5 clk = 0; rst = 1;      // 15
    #5 clk = 1;               // 20: rst=1
    #5 clk = 0; f = 1;        // 25: rst=1
    #5 f = 0; clk = 1;        // 30: rst=1
    #2 rst = 0;               // 32
    #3 clk = 0;               // 35
    #5 clk = 1;               // 40: rst=0
    #2 rst = 1;               // 42
    #3 clk = 0; f = 1;        // 45: rst=1
    #5 clk = 1;               // 50: rst=1
    #5;
  end
endmodule
