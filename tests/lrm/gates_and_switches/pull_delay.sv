// 28.10: a pull source has no delay specification.
module top;
  wire a;
  pullup #3 u1 (a);
endmodule
