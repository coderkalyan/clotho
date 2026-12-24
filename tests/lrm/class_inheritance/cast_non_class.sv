// 6.24.2, 6.22.5: $cast between a class handle and an integer, called as a function,
// is no compile-time error; it returns 0 and assigns nothing.
module t;
  class Base;
    int v = 3;
  endclass

  initial begin
    Base b;
    int n;
    int ok;

    b = new;
    n = 5;
    ok = $cast(b, n);
    $display("integer to handle: %0d v %0d", ok, b.v);
    ok = $cast(n, b);
    $display("handle to integer: %0d n %0d", ok, n);
  end
endmodule
