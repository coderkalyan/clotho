// 7.8.6, Table 7-1, 7.10.1: a queue member of a nonexistent struct entry is empty, so its
// element reads as nonexistent. Neither the entry nor the element is allocated.
module top;
  typedef struct {
    int q[$];
  } s_t;
  s_t a[string];
  initial begin
    a["k"].q.push_back(3);
    $display("value %0d", a["miss"].q[0]);
    $display("num %0d exists %0d", a.num(), a.exists("miss"));
  end
endmodule
