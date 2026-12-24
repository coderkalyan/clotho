// 28.13: supply becomes strong in an nmos, before the output meets another driver, so it
// conflicts with a strong 0.
module top;
  wire (supply1, supply0) su1 = 1'b1;
  wire w;
  nmos n4 (w, su1, 1'b1);
  assign w = 1'b0;
  initial #1 $display("%b", w);
endmodule
