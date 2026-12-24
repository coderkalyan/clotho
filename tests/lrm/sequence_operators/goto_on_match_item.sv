// Goto repetition does not apply to a Boolean with a match item attached.
module top;
  bit clk, a, b, c;
  property p;
    int v;
    @(posedge clk) a ##1 (b, v = 1)[->2] ##1 c;
  endproperty
  cover property (p) $display("match");
endmodule
