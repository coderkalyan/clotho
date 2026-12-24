// 7.8.5, 7.9.2, 7.9.3: with struct indices at both levels, exists() and delete() on
// an inner array touch that inner array only.
module top;
  typedef struct {
    int a, b;
  } key_t;
  int v[key_t][key_t];
  key_t k1, k2;
  initial begin
    k1 = '{1, 2};
    k2 = '{3, 4};
    v[k1][k2] = 1;
    v[k2][k2] = 2;
    $display("exists %0d %0d", v[k1].exists(k2), v[k1].exists(k1));
    v[k1].delete(k2);
    $display("inner num %0d %0d", v[k1].num(), v[k2].num());
    $display("outer num %0d value %0d", v.num(), v[k2][k2]);
  end
endmodule
