// 7.2.2, 13.4.1: a function returns a structure as a whole, by a return
// statement or through members of its own name; the result can be compared.
module t;
  typedef struct {
    int a;
    struct {
      int p;
      int q[2];
    } n;
  } st;
  st x;

  function automatic st by_return(int k);
    st r;
    r.a = k;
    r.n.p = k + 1;
    r.n.q[1] = k + 2;
    return r;
  endfunction

  function automatic st by_name(int k);
    by_name.a = k;
    by_name.n.p = by_name.a + 1;
    by_name.n.q[1] = by_name.n.p + 1;
  endfunction

  initial begin
    x = by_return(1);
    $display("by return %0d %0d %0d %0d", x.a, x.n.p, x.n.q[0], x.n.q[1]);
    x = by_name(5);
    $display("by name %0d %0d %0d %0d", x.a, x.n.p, x.n.q[0], x.n.q[1]);
    $display("compared %b %b", by_return(5) == by_name(5), x == by_return(4));
    $display("compared case %b %b", by_return(5) === by_name(5), x === by_return(4));
  end
endmodule
