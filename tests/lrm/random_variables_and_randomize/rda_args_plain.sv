// 18.11, 18.11.1: an argument of randomize() may name a variable that is not declared rand; for that
// call it is a random variable, and the others are not.
module top;
  class C;
    rand int d[];
    rand int q[$];
    rand int x;
    int plain[];
  endclass

  C p = new;
  int d_was[], q_was[], plain_was[];
  int x_was, ok;

  function automatic int changed(int now[], int was[]);
    int n = 0;
    foreach (now[i]) if (now[i] != was[i]) n++;
    return n;
  endfunction

  initial begin
    p.d = new[8];
    repeat (6) p.q.push_back(0);
    p.plain = new[4];
    d_was = p.d;
    q_was = p.q;
    plain_was = p.plain;
    x_was = p.x;
    ok = p.randomize(plain);
    $display("plain: ok=%0d d=%0d q=%0d x=%0d plain=%0d", ok,
             changed(p.d, d_was), changed(p.q, q_was), p.x != x_was, changed(p.plain, plain_was));
  end
endmodule
