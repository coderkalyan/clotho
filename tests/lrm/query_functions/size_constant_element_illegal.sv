// 20.7, 6.23: in a constant expression the argument cannot refer to an element
// of a dynamic object, though the element has a fixed size.
module top;
  int q[$][4];
  localparam int N = $size(q[0]);
endmodule
