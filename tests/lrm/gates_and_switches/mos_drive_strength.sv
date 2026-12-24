// 28.3.2: a MOS switch cannot have a drive strength specification.
module top;
  wire o;
  logic d, c;
  nmos (strong1, strong0) s1 (o, d, c);
endmodule
