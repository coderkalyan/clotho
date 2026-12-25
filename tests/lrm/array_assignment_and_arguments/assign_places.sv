module top;
  typedef struct {
    int head;
    int q [$];
    int tail;
  } box_t;
  int f [3];
  box_t s;
  int nq [$][$];
  initial begin
    f = '{1, 2, 3};
    s.head = 4;
    s.tail = 5;
    s.q = f;
    $display("member %0d: %0d %0d %0d", s.q.size(), s.q[0], s.q[1], s.q[2]);
    $display("other members: %0d %0d", s.head, s.tail);
    nq = '{'{8}, '{9}};
    nq[0] = f;
    $display("queue element %0d: %0d %0d %0d", nq[0].size(), nq[0][0], nq[0][1], nq[0][2]);
    $display("other element %0d: %0d", nq[1].size(), nq[1][0]);
    $finish;
  end
endmodule
