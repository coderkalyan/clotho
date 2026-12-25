// 20.6.1: outside a constant expression the operand may be a hierarchical
// reference or an element of a dynamic object. It is not read.
module sub;
  integer v;
endmodule

module top;
  sub  u();
  byte q[$];
  initial begin
    $display("hierarchical %s", $typename(u.v));
    $display("queue element %s", $typename(q[0]));
  end
endmodule
