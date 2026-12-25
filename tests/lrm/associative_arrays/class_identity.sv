// 7.8.3: a class index is the object, not its contents or the handle's type.
module top;
  class C;
    int v;
  endclass
  class D extends C;
    int w;
  endclass
  int a[C];
  C c1, c2, h;
  D d;
  initial begin
    c1 = new;
    c2 = new;
    d = new;
    a[c1] = 1;
    a[c2] = 2;
    a[d] = 3;
    $display("num %0d", a.num());
    c1.v = 99;
    $display("after change %0d", a[c1]);
    h = d;
    $display("through base handle %0d", a[h]);
  end
endmodule
