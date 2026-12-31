// A slice that reaches outside a dynamic array is an evaluation error, even if part of it exists
// (18.5.12, ruling). It is not cut at the end as a queue slice is. The call returns 0 and leaves
// n as it was (18.6.3). A base of 2**32 + 1 is outside too, although its lower 32 bits are 1.
module t;
  class C;
    rand int n;
    int d[] = '{1, 2, 4, 8};
    longint p;
    constraint c { n == d[p +: 2].sum(); }
  endclass

  C c;

  task automatic show(longint p);
    int ret;
    c.p = p;
    c.n = 7;
    ret = c.randomize();
    $display("d[%0d +: 2] returned %0d: %0d", p, ret, c.n);
  endtask

  initial begin
    c = new;
    show(3);
    show(-1);
    show(4);
    show(64'h1_0000_0001);
    show(2);
  end
endmodule
