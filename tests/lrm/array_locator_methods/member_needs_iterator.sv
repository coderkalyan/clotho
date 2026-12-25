// Only the iterator is added to the scope; a bare name is not a member of the element (7.12).
module top;
  typedef struct {
    int id;
    int v;
  } pair_t;
  int id = 2;
  pair_t q[$] = '{'{1, 10}, '{2, 20}};
  int r[$];
  initial begin
    r = q.find_first_index(x) with (x.id == id);
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
