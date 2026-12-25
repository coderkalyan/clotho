// 10.9, 8.5: a pattern can be assigned to a property of an object; other objects are unaffected.
module top;
  class box;
    struct { int x; int y; } p;
  endclass
  box b1, b2;
  initial begin
    b1 = new;
    b2 = new;
    b1.p = '{1, 2};
    b2.p = '{3, 4};
    $display("%0d,%0d %0d,%0d", b1.p.x, b1.p.y, b2.p.x, b2.p.y);
  end
endmodule
