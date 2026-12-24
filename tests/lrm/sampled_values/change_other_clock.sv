// With an explicit clock the value at the tick of the assertion is compared with the
// one at the last strictly prior tick of that clock. Bit n of a result is set if the
// function was true at tick n of clk1.
module top;
  bit clk1, clk2, b;
  int n = 1;
  bit [1:5] rose, fell;

  cover property (@(posedge clk1) $rose(b, @(posedge clk2))) rose[n] = 1;
  cover property (@(posedge clk1) $fell(b, @(posedge clk2))) fell[n] = 1;

  initial begin
    #10 clk2 = 1;                       // 10: b=0
    #2 clk2 = 0; b = 1;
    #3 clk1 = 1;                        // 15: tick 1, b=1
    #5 clk1 = 0; n = 2;
    #5 clk1 = 1;                        // 25: tick 2, b=1
    #5 clk1 = 0; n = 3; clk2 = 1;       // 30: b=1
    #2 clk2 = 0;
    #3 clk1 = 1;                        // 35: tick 3, b=1
    #2 clk1 = 0; n = 4; b = 0;
    #3 clk1 = 1; clk2 = 1;              // 40: tick 4 and a tick of clk2, b=0
    #2 clk1 = 0; n = 5; clk2 = 0; b = 1;
    #3 clk1 = 1;                        // 45: tick 5, b=1
    #5;
    $display("$rose at ticks %b", rose);
    $display("$fell at ticks %b", fell);
  end
endmodule
