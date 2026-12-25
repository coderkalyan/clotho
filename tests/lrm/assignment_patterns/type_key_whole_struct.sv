// 10.9.2: a key naming a structure type sets the whole member; int applies to the others only.
module top;
  typedef struct { int x; int y; } pair_t;
  struct { pair_t p; int n; } s;
  initial begin
    s = '{pair_t:'{1, 2}, int:9};
    $display("p=%0d,%0d n=%0d", s.p.x, s.p.y, s.n);
  end
endmodule
