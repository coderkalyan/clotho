// 10.9, Syntax 10-5: the type name before a pattern can have a package scope.
package types_pkg;
  typedef struct { int x; int y; } pair_t;
endpackage

module top;
  types_pkg::pair_t s;
  initial begin
    s = types_pkg::pair_t'{1, 2};
    $display("%0d %0d", s.x, s.y);
  end
endmodule
