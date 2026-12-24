// The legal twin of struct_without_with: the expression has an ordered type (7.12.1).
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;
  pair_t q[$] = '{'{3, 1}, '{2, 5}};
  pair_t r[$];
  initial begin
    r = q.min() with (item.a);
    $display("min %0d %0d", r[0].a, r[0].b);
  end
endmodule
