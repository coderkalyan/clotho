// A slice with constant bounds that reaches outside the declared range of a fixed array is an
// evaluation error (7.4.5, 18.5.12, ruling), at either end of the descending range [6:2] and
// below the ascending range [2:6]. The call returns 0 and leaves n as it was (18.6.3). The
// slices from 2 to 4 are inside both ranges. Element i holds 2**i.
module t;
  class C;
    rand int n;
    int down[6:2] = '{64, 32, 16, 8, 4};
    int up[2:6] = '{4, 8, 16, 32, 64};
    int kind;
    constraint c {
      if (kind == 0) n == down[7:5].sum();
      if (kind == 1) n == down[3:1].sum();
      if (kind == 2) n == up[1:3].sum();
      if (kind == 3) n == down[4:2].sum();
      if (kind == 4) n == up[2:4].sum();
    }
  endclass

  C c;

  task automatic show(int kind, string name);
    int ret;
    c.kind = kind;
    c.n = 7;
    ret = c.randomize();
    $display("%s returned %0d: %0d", name, ret, c.n);
  endtask

  initial begin
    c = new;
    show(0, "down[7:5]");
    show(1, "down[3:1]");
    show(2, "up[1:3]");
    show(3, "down[4:2]");
    show(4, "up[2:4]");
  end
endmodule
