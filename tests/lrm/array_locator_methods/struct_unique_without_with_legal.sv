// The legal twin of struct_unique_without_with; whole structures are returned (7.12.1).
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;
  pair_t q[$] = '{'{1, 10}, '{5, 50}, '{1, 30}};
  pair_t r[$];
  int ones, fives;
  initial begin
    r = q.unique(x) with (x.a);
    foreach (r[i]) begin
      if (r[i].a == 1 && (r[i].b == 10 || r[i].b == 30)) ones++;
      if (r[i].a == 5 && r[i].b == 50) fives++;
    end
    $display("size %0d", r.size());
    $display("1 10 or 1 30: %0d", ones);
    $display("5 50: %0d", fives);
  end
endmodule
