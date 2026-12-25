// 6.19, footnote 19: a type identifier that denotes logic may be the base, with a packed
// dimension of its own.
module top;
  typedef logic state4_t;
  enum state4_t [2:0] {A, B = 5} v;
  initial begin
    $display("%0d %b", $bits(v), v);
    v = B;
    $display("%b", v);
  end
endmodule
