// 18.4: resizing an array of class handles keeps the existing objects from the
// front and randomizes their content. randomize() allocates no object, so each
// added element is null. The array is resized before its elements are
// randomized, so an object that is cut off is not randomized.
class Item;
  int id;
  rand bit [7:0] v;
  constraint k { v == id + 10; }
  function new(int id);
    this.id = id;
  endfunction
endclass

class C;
  int n;
  rand Item d [];
  rand Item q [$];
  constraint sizes { d.size == n; q.size == n; }
endclass

module top;
  C p = new;
  Item one, two, three, four;
  int ok;

  function string describe(Item it);
    if (it == null) return "null";
    return $sformatf("id=%0d v=%0d", it.id, it.v);
  endfunction

  initial begin
    one = new(1);
    two = new(2);
    three = new(3);
    four = new(4);
    p.d = new [2];
    p.d[0] = one;
    p.d[1] = two;
    p.q.push_back(three);
    p.q.push_back(four);
    p.n = 3;
    ok = p.randomize();
    $display("grow ok=%0d d=%0d q=%0d", ok, p.d.size(), p.q.size());
    foreach (p.d[i]) $display("  d[%0d] %s", i, describe(p.d[i]));
    foreach (p.q[i]) $display("  q[%0d] %s", i, describe(p.q[i]));
    $display("  same objects %b", p.d[0] == one && p.d[1] == two
             && p.q[0] == three && p.q[1] == four);
    one.v = 0;
    two.v = 0;
    three.v = 0;
    four.v = 0;
    p.n = 1;
    ok = p.randomize();
    $display("shrink ok=%0d d=%0d q=%0d", ok, p.d.size(), p.q.size());
    $display("  d[0] %s", describe(p.d[0]));
    $display("  q[0] %s", describe(p.q[0]));
    $display("  same objects %b", p.d[0] == one && p.q[0] == three);
    $display("  cut off: %s, %s", describe(two), describe(four));
  end
endmodule
