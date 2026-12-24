// A system function in an assertion is applied to the sampled value of its argument. v
// changes in the time step of each tick, before the edge. Bit n of a result is set if
// the function was true at tick n.
module top;
  bit clk;
  logic [3:0] v;
  int n = 1;
  bit [1:3] unknown, onehot;

  cover property (@(posedge clk) $isunknown(v)) unknown[n] = 1;
  cover property (@(posedge clk) $onehot(v)) onehot[n] = 1;

  initial begin
    #5 v = 4'b0001; clk = 1;  // 1: sampled as xxxx
    #5 clk = 0; n = 2;
    #5 v = 4'b0011; clk = 1;  // 2: sampled as 0001
    #5 clk = 0; n = 3;
    #5 v = 4'bxxxx; clk = 1;  // 3: sampled as 0011
    #5;
    $display("$isunknown at ticks %b", unknown);
    $display("$onehot at ticks %b", onehot);
  end
endmodule
