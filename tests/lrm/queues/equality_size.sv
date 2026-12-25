// 7.10, 11.4.5: queues with different numbers of elements are unequal. An extra
// element of 0 does not match a missing one, and x bits in the elements both have
// do not leave the relation open.
module top;
  int two[$] = {1, 2};
  int three[$] = {1, 2, 3};
  int zero[$] = {1, 2, 0};
  int none[$];
  int empty[$];
  logic [3:0] u[$] = {4'bxxxx};
  logic [3:0] v[$] = {4'd1, 4'd2};

  initial begin
    $display("shorter first %0d %0d", two == three, two != three);
    $display("longer first %0d %0d", three == two, three != two);
    $display("extra 0 %0d %0d", two == zero, zero == two);
    $display("empty and not %0d", none == two);
    $display("both empty %0d", none == empty);
    $display("x in common %b %b", u == v, u != v);
  end
endmodule
