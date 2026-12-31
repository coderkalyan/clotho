// A constraint block that is off is not considered (18.9), so its slice outside the array and
// the x in its bound cause no error. The block that is on still applies.
module t;
  class C;
    rand int n;
    int d[] = '{1, 2, 4, 8};
    int q[$] = {1, 2, 4, 8};
    int p = 3;
    integer lo = 'x;
    constraint outside { n == d[p +: 2].sum(); }
    constraint unknown { n == q[lo:2].sum(); }
    constraint valid { n == q[p:$].sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.outside.constraint_mode(0);
    c.unknown.constraint_mode(0);
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
