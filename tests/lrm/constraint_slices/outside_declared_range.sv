// Whether a slice is outside a fixed array depends on the declared range (7.4.5, 18.5.12,
// ruling). In [3:8] and [8:3] there is no element 2, so [2 +: 2] and [3 -: 2] are evaluation
// errors, although 2 is a valid position counted from 0. The call returns 0 and leaves n as it
// was (18.6.3). Element i holds 2**i.
module t;
  class C;
    rand int n;
    int up[3:8] = '{8, 16, 32, 64, 128, 256};
    int down[8:3] = '{256, 128, 64, 32, 16, 8};
    int kind, first, last;
    constraint c {
      if (kind == 0) n == up[first +: 2].sum();
      if (kind == 1) n == down[first +: 2].sum();
      if (kind == 2) n == up[last -: 2].sum();
      if (kind == 3) n == down[last -: 2].sum();
    }
  endclass

  C c;

  task automatic show(int first, int last);
    int ret;
    c.first = first;
    c.last = last;
    $write("[%0d +: 2] and [%0d -: 2]", first, last);
    for (int kind = 0; kind < 4; kind++) begin
      c.kind = kind;
      c.n = 7;
      ret = c.randomize();
      $write(" returned %0d: %0d%s", ret, c.n, kind < 3 ? "," : "\n");
    end
  endtask

  initial begin
    c = new;
    show(2, 3);
    show(3, 4);
  end
endmodule
