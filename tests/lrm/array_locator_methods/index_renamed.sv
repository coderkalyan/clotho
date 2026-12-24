// With another name for the index method, item.index is the element's member (7.12.4).
module top;
  typedef struct {
    int index;
    int v;
  } idx_t;
  idx_t q[$] = '{'{0, 10}, '{5, 20}, '{2, 30}};
  idx_t r[$];
  initial begin
    r = q.find(item, iter_index) with (item.index != item.iter_index);
    $display("size %0d value %0d", r.size(), r[0].v);
  end
endmodule
