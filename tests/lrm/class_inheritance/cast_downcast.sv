// 8.16: $cast assigns a superclass handle when the object is of the destination
// class or of a class derived from it, and any handle that could be assigned directly.
module t;
  class Base;
    int id = 1;
  endclass

  class Mid extends Base;
    int m = 2;
  endclass

  class Leaf extends Mid;
    int l = 3;
  endclass

  initial begin
    Base b;
    Mid m;
    Mid exact;
    Leaf l;
    Leaf l2;
    int ok;
    int n;

    exact = new;
    b = exact;
    ok = $cast(m, b);
    $display("same class: %0d same object %0d", ok, m == exact);

    l = new;
    b = l;
    ok = $cast(m, b);
    n = m.m;
    $display("derived class: %0d same object %0d m %0d", ok, m == l, n);

    $cast(l2, b);
    $display("task: same object %0d l %0d", l2 == l, l2.l);

    l2 = null;
    ok = $cast(l2, l);
    $display("equal types: %0d same object %0d", ok, l2 == l);

    b = null;
    ok = $cast(b, l);
    $display("upcast: %0d same object %0d", ok, b == l);
  end
endmodule
