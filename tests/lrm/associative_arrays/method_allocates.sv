// 7.8.7, 7.10.4: a method that can update the nonexistent element it is called on
// allocates it. So does writing element 0 of a nonexistent queue (7.10.1).
module top;
  typedef struct {
    int n = 4;
    int q[$];
  } rec_t;
  int q[string][$], z[string][$];
  int n[int][int][$];
  rec_t s[int];
  initial begin
    q["a"].push_back(5);
    $display("push_back num %0d size %0d", q.num(), q["a"].size());
    n[1][2].push_back(6);
    $display("nested num %0d %0d size %0d", n.num(), n[1].num(), n[1][2].size());
    s[1].q.push_back(7);
    $display("member num %0d n %0d size %0d", s.num(), s[1].n, s[1].q.size());
    z["new"][0] = 8;
    $display("element 0 num %0d size %0d", z.num(), z["new"].size());
  end
endmodule
