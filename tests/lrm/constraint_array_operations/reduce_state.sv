// Each reduction method joins all elements with its own operator (7.12.3, 18.5.7.2). The
// parentheses of a method call without arguments are optional (7.12).
module t;
  class C;
    rand int s, p, a, o, x;
    bit [7:0] v[3] = '{14, 6, 2};
    constraint c {
      s == v.sum;
      p == v.product;
      a == v.and;
      o == v.or;
      x == v.xor;
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("sum %0d", c.s);
    $display("product %0d", c.p);
    $display("and %0d", c.a);
    $display("or %0d", c.o);
    $display("xor %0d", c.x);
  end
endmodule
