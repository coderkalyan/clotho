// 6.7.1, 23.3.3.3: an unconnected trireg input has never been driven, so it keeps
// its initial x; the z of the missing connection does not replace it.
module child(input trireg p);
endmodule

module top;
  child c(.p());

  initial #1 $display("%b", c.p);
endmodule
