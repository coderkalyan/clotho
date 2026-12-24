// 10.9.2, 6.22.1: a type key sets matching types only, not other 32-bit types: they differ
// from int in state count (g), sign (u) or range direction (r).
module top;
  struct { int i; integer g; bit [31:0] u; bit signed [0:31] r; } s;
  initial begin
    s = '{default:0, int:1};
    $display("i=%0d g=%0d u=%0d r=%0d", s.i, s.g, s.u, s.r);
  end
endmodule
