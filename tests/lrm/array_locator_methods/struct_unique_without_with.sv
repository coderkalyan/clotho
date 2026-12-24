// unique too needs a with clause if < is not defined for the element, though == is (7.12.1).
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;
  pair_t q[$] = '{'{1, 10}, '{5, 50}, '{1, 30}};
  pair_t r[$];
  initial begin
    r = q.unique();
    $display("size %0d", r.size());
  end
endmodule
