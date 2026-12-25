// 10.9.1, 10.9.2, 9.4.2: a pattern is assigned as one value. An element or member whose key gives
// it its old value does not change, though the default differs, so nothing waiting on it runs.
module top;
  int a [3] = '{0, 0, 5};
  struct { int x; int y; } s = '{0, 5};
  int n0, n2, nx, ny;
  always @(a[0]) n0++;
  always @(a[2]) n2++;
  always @(s.x) nx++;
  always @(s.y) ny++;
  initial begin
    #1 a = '{2:5, default:1};
    #1 $display("blocking: %0d %0d", n0, n2);
    a <= '{2:5, default:2};
    #1 $display("nonblocking: %0d %0d", n0, n2);
    s = '{y:5, default:1};
    #1 $display("structure: %0d %0d", nx, ny);
  end
endmodule
