// 5.9: a cast of a string literal to a packed array type follows the rules of the
// assignment: right-justified.
module t;
  typedef logic [23:0] vec_t;
  initial begin
    $display("wider %h", vec_t'("A"));
    $display("narrower %h", vec_t'("hello"));
  end
endmodule
