// 7.9.11, 7.8.5: typed patterns as keys of a literal, for struct and queue indices.
module top;
  typedef struct {
    int a, b;
  } key_t;
  typedef int q_t[$];
  int s[key_t] = '{key_t'{3, 4}: 20, key_t'{1, 2}: 10, default: -1};
  int q[q_t] = '{q_t'{1, 2}: 5, default: -2};
  key_t k;
  q_t v;
  initial begin
    k = '{1, 2};
    $display("struct %0d", s[k]);
    k = '{3, 4};
    $display("struct %0d", s[k]);
    k = '{1, 4};
    $display("struct default %0d num %0d", s[k], s.num());
    v = {1, 2};
    $display("queue %0d", q[v]);
    v = {1};
    $display("queue default %0d num %0d", q[v], q.num());
  end
endmodule
