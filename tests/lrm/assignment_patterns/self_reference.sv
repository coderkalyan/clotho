// 10.9, 10.4.1: a pattern is evaluated from the old value of the variable it is assigned to.
module top;
  int a [2] = '{1, 2};
  struct { int x; int y; } s = '{3, 4};
  int d [3] = '{1, 5, 9};
  int k [3] = '{1, 2, 3};
  initial begin
    a = '{a[1], a[0]};
    $display("array: %0d %0d", a[0], a[1]);
    s = '{s.y, s.x};
    $display("structure: %0d %0d", s.x, s.y);
    d = '{default:d[0] + 1};
    $display("default: %0d %0d %0d", d[0], d[1], d[2]);
    k = '{1:k[0], default:k[1]};
    $display("key and default: %0d %0d %0d", k[0], k[1], k[2]);
  end
endmodule
