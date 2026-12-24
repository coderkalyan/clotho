// 23.5: an extern declaration is visible only at the level where it is declared, so the
// outermost module sub has none to take its ports from.
module top;
  extern module sub(input logic [7:0] a);
  module sub(.*);
  endmodule
  sub u(8'h11);
endmodule

module sub(.*); endmodule
