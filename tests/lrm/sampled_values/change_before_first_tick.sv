// Up to and including the time step of the first tick of f, the comparison is with the
// default sampled value. Bit n of a result is set if $rose was true at tick n of clk.
module top;
  bit clk, f;
  bit high = 1;
  bit low;
  int n = 1;
  bit [1:3] high_rose, low_rose;

  cover property (@(posedge clk) $rose(high, @(posedge f))) high_rose[n] = 1;
  cover property (@(posedge clk) $rose(low, @(posedge f))) low_rose[n] = 1;

  initial begin
    low = 1;
    #5 clk = 1;               // 1: before the first tick of f
    #5 clk = 0; n = 2;
    #5 clk = 1; f = 1;        // 2: in the time step of that tick
    #5 clk = 0; n = 3;
    #5 clk = 1;               // 3: after it
    #5;
    $display("declared as 1: rose at ticks %b", high_rose);
    $display("declared as 0: rose at ticks %b", low_rose);
  end
endmodule
