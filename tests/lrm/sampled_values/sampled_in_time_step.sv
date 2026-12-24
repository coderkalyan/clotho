// The sampled value of a variable is its Preponed value throughout a time step, up to
// and including the Postponed region.
module top;
  bit clk;
  int v = 1;
  initial begin
    #10 v = 2;
    $strobe("strobe: current=%0d sampled=%0d", v, $sampled(v));
    $display("at once: current=%0d sampled=%0d", v, $sampled(v));
    #0;
    $display("after #0: current=%0d sampled=%0d", v, $sampled(v));
    #1;
    $display("next step: current=%0d sampled=%0d", v, $sampled(v));
  end
endmodule
