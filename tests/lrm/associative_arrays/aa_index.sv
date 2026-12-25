// 7.8.5: an associative array is a legal index type, compared by its entries.
module top;
  typedef int set_t[int];
  int a[set_t];
  set_t k1, k2, r;
  int status;
  initial begin
    k1[1] = 10;
    k1[2] = 20;
    a[k1] = 5;
    k2[2] = 20;
    k2[1] = 10;
    $display("same entries %0d", a.exists(k2));
    k2[1] = 11;
    $display("other value %0d", a.exists(k2));
    status = a.first(r);
    $display("first %0d: num %0d values %0d %0d", status, r.num(), r[1], r[2]);
    k1.delete(1);
    $display("changed variable %0d", a.exists(k1));
    $display("read index %0d", a.exists(r));
  end
endmodule
