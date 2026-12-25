// 7.9.4, 7.8.5: first() copies a whole struct index, queue and struct members
// included; changing the copy does not change the entry's index.
module top;
  typedef struct {
    int a, b;
  } in_t;
  typedef struct {
    string name;
    in_t i;
    int q[$];
  } key_t;
  int a[key_t];
  key_t k, r;
  int status;
  initial begin
    k.name = "n";
    k.i = '{1, 2};
    k.q = {3, 4};
    a[k] = 5;
    status = a.first(r);
    $display("first %0d", status);
    $display("read %s %0d %0d", r.name, r.i.a, r.i.b);
    $display("queue %0d: %0d %0d", r.q.size(), r.q[0], r.q[1]);
    r.q.push_back(9);
    $display("exists changed %0d original %0d", a.exists(r), a.exists(k));
  end
endmodule
