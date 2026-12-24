// 20.6.2, 20.7: a queue property reports the state of the object the handle
// refers to.
class C;
  int q[$];
endclass

module top;
  C a, b, h;
  initial begin
    a = new;
    b = new;
    a.q = '{1, 2, 3};
    h = a;
    $display("a: size %0d right %0d bits %0d", $size(h.q), $right(h.q), $bits(h.q));
    h = b;
    $display("b: size %0d right %0d bits %0d", $size(h.q), $right(h.q), $bits(h.q));
  end
endmodule
