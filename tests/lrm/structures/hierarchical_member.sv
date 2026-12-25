// 23.6, 23.7: the members of a structure in another instance are read and
// written through its hierarchical name.
module sub;
  typedef struct {
    int a;
    struct {
      int q[2];
    } n;
  } st;
  st s;
  int seen;

  function void look();
    seen = s.a * 10 + s.n.q[1];
  endfunction
endmodule

module t;
  sub u1 ();
  sub u2 ();

  initial begin
    u1.s.a = 1;
    u1.s.n.q[1] = 2;
    u2.s.a = 3;
    u2.s.n.q[1] = 4;
    u1.look();
    u2.look();
    $display("%0d %0d", u1.seen, u2.seen);
    $display("%0d %0d", u1.s.n.q[1], u2.s.a);
  end
endmodule
