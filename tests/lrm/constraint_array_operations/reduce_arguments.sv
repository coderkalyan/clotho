// The arguments of randomize are its only random variables. They can make an array declared
// without rand random, and turn the other side of a reduction constraint into state (18.11).
module t;
  class C;
    rand int n;
    bit [3:0] s[2] = '{4, 5};
    constraint c { n == s.sum() with (int'(item)); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize(n);
    $display("randomize(n): %0d, %0d = %0d + %0d", ret, c.n, c.s[0], c.s[1]);
    c.n = 30;
    ret = c.randomize(s);
    $display("randomize(s): %0d, %0d = %0d + %0d", ret, c.n, c.s[0], c.s[1]);
  end
endmodule
