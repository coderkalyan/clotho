// An input clockvar cannot be written.
module top;
  bit clk = 0;
  int v = 0;

  clocking cb @(posedge clk);
    input v;
  endclocking

  initial #10 clk = 1;

  initial begin
    @(cb);
    cb.v <= 1;
  end
endmodule
