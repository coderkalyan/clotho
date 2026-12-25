module top;
  int a [3];
  int d [];
  int none [$];
  initial begin
    a = '{1, 2, 3};
    d = '{7, 8, 9, 10};
    a = d;
    $display("long source: %0d %0d %0d", a[0], a[1], a[2]);
    d = '{7};
    a = d;
    $display("short source: %0d %0d %0d", a[0], a[1], a[2]);
    a = none;
    $display("empty source: %0d %0d %0d", a[0], a[1], a[2]);
    d = '{7, 8, 9};
    a[0:1] = d;
    $display("slice target: %0d %0d %0d", a[0], a[1], a[2]);
    $finish;
  end
endmodule
