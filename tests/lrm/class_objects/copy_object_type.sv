// 8.12, 8.21: copying through a superclass handle duplicates the object that the
// handle refers to. The superclass may be abstract, as the object is not of
// that class and no constructor is called.
virtual class Base;
  int j = 5;
endclass

class Extended extends Base;
  int x;
endclass

module top;
  Extended e1, e2;
  Base b2, b3;
  initial begin
    e1 = new;
    e1.x = 3;
    b2 = e1;
    b3 = new b2;
    if ($cast(e2, b3)) $display("copy is Extended: j %0d, x %0d", e2.j, e2.x);
    else $display("copy is not Extended");
    $display("new object %0d", b3 != b2);
  end
endmodule
