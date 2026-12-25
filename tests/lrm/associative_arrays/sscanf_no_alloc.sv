// 21.3.4.3, 7.8.7: $sscanf assigns only the items it matched, so an entry named by any
// other argument, or by a part of one, is not allocated.
module top;
  typedef struct {
    int w;
  } st_t;
  int s[int], p[int];
  int q[int][$];
  st_t st[int];
  int status;
  initial begin
    status = $sscanf("", "%d", s[2]);
    $display("no input %0d num %0d", status, s.num());
    status = $sscanf("5 abc", "%d %d", p[3], p[4]);
    $display("one of two %0d num %0d", status, p.num());
    $display("exists %0d %0d", p.exists(3), p.exists(4));
    status = $sscanf("qq", "%d", q[1][0]);
    $display("queue element %0d num %0d", status, q.num());
    status = $sscanf("qq", "%d", st[1].w);
    $display("member %0d num %0d", status, st.num());
  end
endmodule
