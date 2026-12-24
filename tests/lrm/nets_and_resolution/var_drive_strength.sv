// 10.3, Syntax 10-1: a drive strength on a continuous assignment to a variable. That it is an
// error is a ruling: 6.5 mentions only a warning.
module top;
  logic v;
  assign (pull1, pull0) v = 1'b1;
endmodule
