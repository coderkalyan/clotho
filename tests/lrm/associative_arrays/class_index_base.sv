// 7.8.3: a base class handle does not index an array of a derived class.
module top;
  class B;
    int v;
  endclass
  class D extends B;
    int w;
  endclass
  int a[D];
  B b;
  D d;
  initial begin
    b = new;
    d = new;
    a[b] = 1;
    $display("num %0d", a.num());
  end
endmodule
