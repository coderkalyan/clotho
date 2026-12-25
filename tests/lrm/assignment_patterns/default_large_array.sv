// 10.9.1: default gives every element of an array the value, of an array of any size, range
// direction, dimension and element type; it is read before any element is written (10.4.1).
module top;
  typedef struct { int a; logic [1:0] b; } e_t;
  logic [3:0] u [100:1];
  int m [3][40];
  e_t es [70];
  e_t ed = '{4, 2'b1x};
  int n [-2:70];
  int t [80];
  int z [128] = '{default: 3};
  int x = 7;
  int sum;
  initial begin
    u = '{default: 4'bx1z0};
    $display("four-state: %b %b %b", u[100], u[17], u[1]);
    m = '{default: x};
    sum = 0;
    foreach (m[i, j]) sum += m[i][j];
    $display("two dimensions: %0d", sum);
    es = '{default: ed};
    $display("structures: %0d %b %0d %b", es[0].a, es[0].b, es[69].a, es[69].b);
    n = '{default: x + 2};
    sum = 0;
    foreach (n[i]) sum += n[i];
    $display("negative bounds: %0d %0d %0d", n[-2], n[70], sum);
    t[7] = 11;
    t = '{default: t[7]};
    $display("own element: %0d %0d %0d", t[0], t[7], t[79]);
    sum = 0;
    foreach (z[i]) sum += z[i];
    $display("initializer: %0d", sum);
    z <= '{default: z[0] + 1};
    $display("before: %0d", z[127]);
    #1 $display("after: %0d %0d", z[0], z[127]);
  end
endmodule
