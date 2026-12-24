// expression2 acts as the iff condition of the clock: its current value at the edge
// counts, not its sampled value. v is n at tick n.
module top;
  bit clk, en;
  int v;
  int value;
  int n = 1;

  cover property (@(posedge clk) $past(v, , en) == value)
    $display("tick %0d: holds", n);

  initial begin
    v = 1; value = 0;
    #5 en = 1; clk = 1;                  // tick 1: counted
    #5 clk = 0; v = 2; n = 2; value = 1;
    #5 en = 0; clk = 1;                  // tick 2: not counted
    #5 clk = 0; v = 3; n = 3; value = 1;
    #5 clk = 1;                          // tick 3
    #5;
  end
endmodule
