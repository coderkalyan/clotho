// 20.6.1: the result of an integral operator is a plain vector [n-1:0], also
// when the operands have a type with a predefined width.
module top;
  int         a, b;
  logic [8:1] c, d;
  initial begin
    $display("int: %s", $typename(a + b));
    $display("logic: %s", $typename(c + d));
  end
endmodule
