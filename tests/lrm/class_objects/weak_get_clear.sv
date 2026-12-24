// 8.30.2 to 8.30.4: each weak reference is an object of its own. get() returns
// the referent until clear(), which affects neither the referent nor another
// weak reference to it.
class C;
  int x = 3;
endclass

module top;
  C c;
  weak_reference #(C) w1, w2;
  initial begin
    c = new;
    w1 = new(c);
    w2 = new(c);
    $display("same reference %0d, same referent %0d", w1 == w2, w1.get() == w2.get());
    $display("referent %0d", w1.get() == c);
    w1.clear();
    $display("cleared is null %0d", w1.get() == null);
    $display("other %0d, referent x %0d", w2.get() == c, c.x);
  end
endmodule
