// 7.8.5: a dynamic array is a legal index type, and an empty one a valid index.
module top;
  typedef int d_t[];
  int a[d_t];
  d_t d;
  initial begin
    a[d] = 1;
    d = '{0};
    $display("one zero exists %0d", a.exists(d));
    a[d] = 2;
    d.delete();
    $display("empty %0d", a[d]);
    $display("num %0d", a.num());
  end
endmodule
