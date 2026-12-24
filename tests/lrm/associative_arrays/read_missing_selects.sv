// 7.8.6, Table 7-1: selecting part of a nonexistent entry reads that part of the
// nonexistent entry value and allocates nothing.
module top;
  typedef struct {
    int x = 7;
    int f[2];
  } st_t;
  st_t s[string];
  int f[string][2];
  int q[string][$];
  logic [3:0] v[string];
  initial begin
    $display("member %0d", s["n"].x);
    $display("array in member %0d", s["n"].f[0]);
    $display("fixed array %0d", f["n"][1]);
    $display("queue %0d", q["n"][0]);
    $display("bit %b", v["n"][0]);
    $display("num %0d %0d %0d %0d", s.num(), f.num(), q.num(), v.num());
  end
endmodule
