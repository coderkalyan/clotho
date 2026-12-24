// An output clockvar cannot be read.
module top;
  bit clk = 0;
  int v = 0;
  int x;

  clocking cb @(posedge clk);
    output v;
  endclocking

  initial #10 clk = 1;

  initial begin
    @(cb);
    x = cb.v;
  end
endmodule
