// 18.4, 18.6.3: an array of a class with a constraint is drawn when the solve succeeds. When the
// constraints cannot be satisfied, randomize() returns 0 and every element keeps its value.
module top;
  class C;
    rand int d[];
    rand int q[$];
    rand int x;
    int lo;
    constraint c { x > lo; x < 8; }
  endclass

  C p = new;
  int ok, same;
  int d_was[], q_was[];

  initial begin
    p.lo = 5;
    p.d = new[4];
    p.q = {0, 0, 0};
    ok = p.randomize();
    $display("ok=%0d d=%0d q=%0d x_ok=%0d", ok, p.d.size(), p.q.size(), p.x > 5 && p.x < 8);
    d_was = p.d;
    q_was = p.q;
    p.lo = 10;
    ok = p.randomize();
    same = 1;
    foreach (p.d[k]) if (p.d[k] != d_was[k]) same = 0;
    foreach (p.q[k]) if (p.q[k] != q_was[k]) same = 0;
    $display("fail ok=%0d same=%0d", ok, same);
  end
endmodule
