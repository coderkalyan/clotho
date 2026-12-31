// The variables of an object whose handle is not rand are state (18.5.8), although the class
// declares them rand. A slice through the handle uses the queue and the bounds of the object
// that the handle refers to at this call, and the call does not change them.
module t;
  class D;
    rand bit [3:0] q[$];
    int lo, hi;
  endclass

  class C;
    rand int n;
    D h;
    constraint c { n == h.q[h.lo:h.hi].sum(); }
  endclass

  C c;
  D a, b;

  task automatic show(string name);
    int ret;
    ret = c.randomize();
    $write("%s returned %0d: %0d of", name, ret, c.n);
    foreach (c.h.q[i]) $write(" %0d", c.h.q[i]);
    $write("\n");
  endtask

  initial begin
    c = new;
    a = new;
    a.q = {1, 2, 4};
    a.lo = 1;
    a.hi = 2;
    b = new;
    b.q = {3, 5, 6, 8};
    b.lo = 0;
    b.hi = 1;
    c.h = a;
    show("a");
    c.h = b;
    show("b");
  end
endmodule
