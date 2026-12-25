// 10.9.2: a default value whose type is that of a structure member sets the member whole,
// at every level the default descends to.
module top;
  typedef struct { int x; int y; } pair_t;
  pair_t v = '{1, 2};
  struct { pair_t p; struct { pair_t q; } in; } s;
  initial begin
    s = '{default:v};
    $display("p=%0d,%0d in.q=%0d,%0d", s.p.x, s.p.y, s.in.q.x, s.in.q.y);
  end
endmodule
