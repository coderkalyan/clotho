// A rand array that randomize() is not asked for is state (18.11), and so is an array
// reached through a handle: a null handle makes the call fail (18.5.12).
module t;
  class Item;
    int v[2] = '{1, 1};
  endclass

  class C;
    rand int n;
    rand bit [3:0] a[2] = '{4, 5};
    constraint c { n == a.sum() with (int'(item)); }
  endclass

  class D;
    rand int n;
    Item h;
    constraint c { n == h.v.sum(); }
  endclass

  C c = new;
  D d = new;
  int ret;

  initial begin
    ret = c.randomize(n);
    $display("unlisted: %0d, %0d = %0d + %0d", ret, c.n, c.a[0], c.a[1]);
    d.h = new;
    ret = d.randomize();
    $display("handle: %0d, %0d", ret, d.n);
    d.h = null;
    d.n = 7;
    ret = d.randomize();
    $display("null: %0d, %0d", ret, d.n);
  end
endmodule
