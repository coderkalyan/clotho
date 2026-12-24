// A global clocking past function is explicitly clocked by definition, so it may be
// used in a disable condition.
module top;
  bit clk, f, rst, ok;

  global clocking gcb @(posedge f);
  endclocking

  assert property (@(posedge clk) disable iff ($rose_gclk(rst)) ok)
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
