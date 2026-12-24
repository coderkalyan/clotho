// 7.4.6, 11.2.2, 7.9.9: comparison and copy of arrays with struct indices whose
// elements are associative arrays.
module top;
  typedef struct {
    string s;
    int n;
  } key_t;
  int a[key_t][int], b[key_t][int], c[key_t][int];
  key_t k1, k2, k3;
  initial begin
    k1 = '{"a", 1};
    k2 = '{"b", 2};
    k3 = '{"b", 3};
    a[k1][5] = 50;
    a[k2][6] = 60;
    b[k2][6] = 60;
    b[k1][5] = 50;
    $display("same == %0d != %0d", a == b, a != b);
    c = a;
    c[k1][5] = 51;
    $display("copy == %0d original %0d", a == c, a[k1][5]);
    b.delete(k2);
    b[k3][6] = 60;
    $display("other key == %0d", a == b);
  end
endmodule
