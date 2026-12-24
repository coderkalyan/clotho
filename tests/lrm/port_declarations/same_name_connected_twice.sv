// Two implicit ports of one name still take only one connection by name.
module m(a, a);
  input a;
endmodule

module top;
  wire x = 1'b1;
  wire y = 1'b1;
  m u(.a(x), .a(y));
endmodule
