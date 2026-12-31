// A comparison with null is a guard (18.5.12), so neither the array nor the bounds of a slice are
// read through a null handle. With an object, they are the ones of that object.
module t;
  class D;
    int q[$] = {1, 2, 4};
    int lo = 1;
  endclass

  class C;
    rand int n;
    D h;
    constraint c { if (h != null) n == h.q[h.lo:$].sum(); else n == -1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("null returned %0d: %0d", ret, c.n);
    c.h = new;
    ret = c.randomize();
    $display("object returned %0d: %0d", ret, c.n);
  end
endmodule
