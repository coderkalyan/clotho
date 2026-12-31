// The position of an indexed slice can be variable, but its size shall be constant (7.4.5).
module t;
  class C;
    rand int n;
    int d[] = '{1, 2, 4, 8};
    int p = 1;
    int count = 2;
    constraint c { n == d[p +: count].sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
