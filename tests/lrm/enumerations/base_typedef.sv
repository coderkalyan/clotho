// 6.19, footnote 19: the base may be a typedef of an integer atom type or of a vector.
module top;
  typedef byte small_t;
  typedef logic [3:0] nibble_t;
  enum small_t {A = -1} v;
  enum nibble_t {B = 9} w;
  initial begin
    v = A;
    $display("byte %0d %0d", $bits(v), v);
    $display("vector %0d %b", $bits(w), w);
    w = B;
    $display("vector member %0d", w);
  end
endmodule
