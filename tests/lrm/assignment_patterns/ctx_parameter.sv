// 10.8: a parameter with an explicit type takes a pattern as its value and as its override.
typedef struct { int x; int y; } pair_t;

module child #(parameter int ID = 1, parameter pair_t P = '{1, 2});
  initial #ID $display("%0d %0d", P.x, P.y);
endmodule

module top;
  child #(.ID(1)) c1 ();
  child #(.ID(2), .P('{y:4, x:3})) c2 ();
endmodule
