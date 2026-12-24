// 9.4.2: a change of a real is an event, even when both values round to the
// same integer.
module top;
  real r = 1.25;

  initial forever @(r) $display("change at %0d", $time);

  initial begin
    #1 r = 1.375;
    #1 r = 1.375;
    #1 r = 2.0;
  end
endmodule
