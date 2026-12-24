// An implicit port that is a concatenation has no name, so none of its parts is a port.
module m({c, d});
  input c, d;
endmodule

module top;
  wire x = 1'b1;
  m u(.c(x));
endmodule
