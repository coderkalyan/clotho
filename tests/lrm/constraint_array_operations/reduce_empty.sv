// A reduction over no elements gives the identity of its operator in the type of the result:
// 0 for sum, or and xor, 1 for product, all ones for and. This is a ruling, since 7.12.3 gives
// no value. It also holds when the call makes the array empty.
module t;
  class C;
    rand int s, p, a, o, x, one_bit, chosen;
    bit [3:0] q[$];
    rand bit [3:0] d[];
    constraint state {
      s == q.sum();
      p == q.product();
      a == q.and();
      o == q.or();
      x == q.xor();
      one_bit == q.and() with (item > 3);
    }
    constraint size { d.size() == 0; }
    constraint random { chosen == d.product(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.d = new[2];
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("sum %0d", c.s);
    $display("product %0d", c.p);
    $display("and %0d", c.a);
    $display("or %0d", c.o);
    $display("xor %0d", c.x);
    $display("and of 1-bit expression %0d", c.one_bit);
    $display("product, size chosen in the call %0d", c.chosen);
  end
endmodule
