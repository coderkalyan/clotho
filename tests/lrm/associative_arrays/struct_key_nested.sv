// 7.8.5: queue, struct and array members of an index are compared in full, each
// within its own bounds.
module top;
  typedef struct {
    int p[$];
    int q[$];
  } qq_t;
  typedef struct {
    int a, b;
  } in_t;
  typedef struct {
    in_t i;
    int f[2];
  } nest_t;
  int x[qq_t], y[nest_t];
  qq_t k;
  nest_t n;
  initial begin
    k.p = {1, 2};
    k.q = {3};
    x[k] = 1;
    k.p = {1};
    k.q = {2, 3};
    $display("queues %0d", x.exists(k));
    n.i = '{1, 2};
    n.f = '{3, 4};
    y[n] = 1;
    $display("same %0d", y.exists(n));
    n.i.b = 9;
    $display("inner struct %0d", y.exists(n));
    n.i.b = 2;
    n.f[1] = 9;
    $display("inner array %0d", y.exists(n));
  end
endmodule
