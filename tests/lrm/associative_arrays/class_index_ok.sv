// 7.8.3: legal counterpart of class_index_base.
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
    a[d] = 1;
    $display("num %0d", a.num());
  end
endmodule
