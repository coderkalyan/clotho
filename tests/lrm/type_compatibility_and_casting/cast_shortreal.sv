// A cast to shortreal drops the precision a shortreal variable cannot hold.
module top;
  real inexact = 0.1;
  real exact = 0.5;
  initial $display("%b %b", shortreal'(inexact) == inexact, shortreal'(exact) == exact);
endmodule
