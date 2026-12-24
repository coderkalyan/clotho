// An implicit port that is a select has no name, even if it selects the whole vector.
module m(a[3:0]);
  input [3:0] a;
endmodule

module top;
  wire [3:0] x = 4'h5;
  m u(.a(x));
endmodule
