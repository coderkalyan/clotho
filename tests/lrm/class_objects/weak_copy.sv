// 8.12, 8.30: a shallow copy of a weak reference is another object with the same
// referent. Clearing one does not clear the other, and the copy of a cleared
// reference is cleared.
class C;
  int x;
endclass

module top;
  C c;
  weak_reference #(C) w1, w2, w3;
  initial begin
    c = new;
    w1 = new(c);
    w2 = new w1;
    $display("another object %0d, same referent %0d", w1 != w2, w2.get() == c);
    w1.clear();
    $display("original cleared: original %0d, copy %0d", w1.get() == null, w2.get() == c);
    w3 = new w1;
    $display("copy of a cleared one is null %0d", w3.get() == null);
  end
endmodule
