// 16.12.14: a sampled value function in an abort condition needs a clock of its
// own; the clock of the property is not inferred.
module top;
  bit clk, a, r;
  assert property (@(posedge clk) sync_accept_on ($rose(r)) a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
