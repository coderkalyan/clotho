// 7.9.4, 7.8.5: first() copies the class handle and the associative array members of a
// struct index; changing the copy does not change the entry's index.
module top;
  class C;
    int v;
  endclass
  typedef struct {
    string s;
    C c;
    int m[int];
  } key_t;
  int a[key_t];
  key_t k, r;
  int status;
  initial begin
    k.s = "n";
    k.c = new;
    k.c.v = 7;
    k.m[1] = 10;
    k.m[2] = 20;
    a[k] = 5;
    status = a.first(r);
    $display("first %0d", status);
    $display("string %s same object %0d property %0d", r.s, r.c == k.c, r.c.v);
    $display("member num %0d values %0d %0d", r.m.num(), r.m[1], r.m[2]);
    $display("value %0d", a[r]);
    r.m[3] = 30;
    $display("exists changed %0d original %0d", a.exists(r), a.exists(k));
  end
endmodule
