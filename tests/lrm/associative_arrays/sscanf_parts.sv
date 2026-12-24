// 21.3.4.3, 7.8.7: $sscanf stores into a queue element inside an entry, into two members of
// one nonexistent entry, and into an entry whose index expression is evaluated once.
module top;
  typedef struct {
    int w;
    string s;
  } st_t;
  int q[int][$];
  st_t st[int];
  int a[int];
  int status, calls;
  function automatic int key(int k);
    calls++;
    return k;
  endfunction
  initial begin
    q[2].push_back(4);
    status = $sscanf("7", "%d", q[2][0]);
    $display("queue element %0d num %0d value %0d", status, q.num(), q[2][0]);
    status = $sscanf("5 ab", "%d %s", st[1].w, st[1].s);
    $display("members %0d num %0d values %0d %s", status, st.num(), st[1].w, st[1].s);
    status = $sscanf("8", "%d", a[key(3)]);
    $display("index %0d calls %0d value %0d", status, calls, a[3]);
  end
endmodule
