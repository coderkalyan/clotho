module top;
  int a [2];
  int d [];
  int ok;
  initial begin
    a = '{1, 2};
    d = '{7, 8, 9};
    ok = $cast(a, d);
    $display("three into two: %0d: %0d %0d", ok, a[0], a[1]);
    d = '{5, 6};
    ok = $cast(a, d);
    $display("two into two: %0d: %0d %0d", ok, a[0], a[1]);
    $finish;
  end
endmodule
