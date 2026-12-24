// 10.8: a connection to an inout port is not an assignment-like context, so it cannot be a pattern.
module child (inout wire [7:0] p [2]);
  initial #1 $display("%0d %0d", p[0], p[1]);
endmodule

module top;
  wire [7:0] x, y;
  assign x = 3;
  assign y = 4;
  child c (.p('{x, y}));
endmodule
