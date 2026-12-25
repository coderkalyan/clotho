// 7.8.7, 6.24.2, 8.16: $cast to a nonexistent class handle element allocates it if the cast
// is valid. If it is not, no assignment is made and nothing is allocated.
module top;
  class B;
  endclass
  class D extends B;
  endclass
  D c[int], n[int][int];
  B b;
  D d;
  int status;
  initial begin
    b = new;
    status = $cast(c[1], b);
    $display("invalid %0d num %0d", status, c.num());
    d = new;
    b = d;
    status = $cast(n[1][2], b);
    $display("valid %0d num %0d same object %0d", status, n[1].num(), n[1][2] == d);
  end
endmodule
