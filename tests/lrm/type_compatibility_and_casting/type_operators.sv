// Type references compare with ==, !=, === and !==, and the result is a constant.
module top;
  byte a;
  localparam bit eq = type(a) == type(byte);
  localparam bit ne = type(a) != type(byte);
  localparam bit case_eq = type(a) === type(int);
  localparam bit case_ne = type(a) !== type(int);
  initial $display("%b %b %b %b", eq, ne, case_eq, case_ne);
endmodule
