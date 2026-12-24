// 6.12: no edge event control on a real variable.
module top;
  real r = 1.25;

  initial forever @(posedge r) $display("change at %0d", $time);

  initial #1 r = 2.0;
endmodule
