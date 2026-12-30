// A with expression can use the loop variable of the enclosing foreach beside item.index
// (18.5.7.1, 7.12.4). Each p[i] is the sum of s[0] to s[i].
module t;
  class C;
    rand int p[4];
    bit [3:0] s[4] = '{3, 1, 4, 1};
    constraint c { foreach (p[i]) p[i] == s.sum() with (item.index <= i ? int'(item) : 0); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d %0d %0d %0d", ret, c.p[0], c.p[1], c.p[2], c.p[3]);
  end
endmodule
