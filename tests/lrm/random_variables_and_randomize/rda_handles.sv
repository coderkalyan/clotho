// 18.4, 18.5.8: the objects that a rand array or queue of handles refers to
// are randomized. The handles do not change, no object is created for a null
// element, and an object's nonrandom members keep their values.
module top;
  class Leaf;
    rand int v;
    int fixed = 5;
  endclass

  class C;
    rand Leaf h[];
    rand Leaf q[$];
  endclass

  C p = new;
  Leaf a = new;
  Leaf b = new;
  Leaf c = new;
  int ok;

  initial begin
    p.h = '{a, null, b};
    p.q.push_back(null);
    p.q.push_back(c);
    ok = p.randomize();
    $display("ok=%0d h=%0d q=%0d", ok, p.h.size(), p.q.size());
    $display("same handles: %0d %0d %0d / %0d %0d", p.h[0] == a,
             p.h[1] == null, p.h[2] == b, p.q[0] == null, p.q[1] == c);
    $display("drawn: %0d %0d %0d", a.v != 0, b.v != 0, c.v != 0);
    $display("fixed: %0d %0d %0d", a.fixed, b.fixed, c.fixed);
  end
endmodule
