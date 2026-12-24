// 5.7.1, 6.19: the value of an enumeration member is evaluated in the context of a
// cast to the base type, so an unsized x or z fills it. The base is signed because
// the range rule then holds whatever the width of the unsized literal.
module t;
  enum logic signed [39:0] {ALL_X = 'hx, ALL_Z = 'hz} e;
  initial begin
    $display("x %h", ALL_X);
    $display("z %h", ALL_Z);
  end
endmodule
