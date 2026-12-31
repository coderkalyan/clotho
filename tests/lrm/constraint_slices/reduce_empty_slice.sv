// A reduction over an empty slice gives the identity of its operator (ruling), in the type of
// the element or of the with expression (7.12.3). All ones is 15 in 4 bits, -1 in an int and 1
// in one bit.
module t;
  class C;
    rand int s, p, a, o, x, a_int, a_bit;
    bit [3:0] q[$] = {3, 5, 9};
    int lo = 2, hi = 1;
    constraint c {
      s == q[lo:hi].sum();
      p == q[lo:hi].product();
      a == q[lo:hi].and();
      o == q[lo:hi].or();
      x == q[lo:hi].xor();
      a_int == q[lo:hi].and() with (int'(item));
      a_bit == q[lo:hi].and() with (item > 3);
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("sum %0d product %0d and %0d or %0d xor %0d", c.s, c.p, c.a, c.o, c.x);
    $display("and of int %0d, and of bit %0d", c.a_int, c.a_bit);
  end
endmodule
