// 10.9.2: a default value shall be castable to each member it sets; a structure of 64 bits is not
// castable to the int n.
module top;
  typedef struct { int x; int y; } pair_t;
  pair_t v = '{1, 2};
  struct { pair_t p; int n; } s;
  initial begin
    s = '{default:v};
    $display("%0d", s.p.x);
  end
endmodule
