// 7.8.7, 7.9.11: a default can be a queue; a nonexistent element reads as it, and
// one allocated by writing a single queue element starts from it.
module top;
  typedef int q_t[$];
  q_t a[string] = '{default: q_t'{1, 2}};
  q_t q;
  initial begin
    q = a["x"];
    $display("read %0d: %0d %0d num %0d", q.size(), q[0], q[1], a.num());
    a["y"][0] = 9;
    q = a["y"];
    $display("write %0d: %0d %0d num %0d", q.size(), q[0], q[1], a.num());
    q = a["x"];
    $display("default %0d %0d", q[0], q[1]);
  end
endmodule
