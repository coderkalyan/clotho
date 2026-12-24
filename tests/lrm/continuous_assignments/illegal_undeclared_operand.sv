// Only the left-hand side declares nets implicitly.
module top;
  wire w;
  assign w = missing;
endmodule
