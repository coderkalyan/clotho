// 7.8.7: assigning through a member that is itself an associative array allocates
// the struct element and the entry inside it.
module top;
  typedef struct {
    int n = 4;
    int m[string];
    int q[$];
  } rec_t;
  rec_t r[int];
  initial begin
    r[1].m["x"] = 7;
    $display("num %0d inner %0d", r.num(), r[1].m.num());
    $display("value %0d", r[1].m["x"]);
    $display("n %0d q size %0d", r[1].n, r[1].q.size());
  end
endmodule
