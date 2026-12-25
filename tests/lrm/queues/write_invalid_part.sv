// 7.10.1: a write to part of a nonexistent element is ignored, with a warning: a
// member, an element of an inner queue, or some bits.
module top;
  typedef struct {
    int n;
    int m;
  } item_t;

  item_t q[$] = '{ '{1, 2} };
  int nq[$][$] = '{ '{3} };
  logic [7:0] v[$] = {8'h45};

  initial begin
    q[5].n = 7;
    $display("member %0d: %0d %0d", q.size(), q[0].n, q[0].m);
    nq[5][0] = 7;
    $display("inner %0d: %0d: %0d", nq.size(), nq[0].size(), nq[0][0]);
    v[5][3:0] = 4'h7;
    $display("bits %0d: %h", v.size(), v[0]);
  end
endmodule
