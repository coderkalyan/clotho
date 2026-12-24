// 18.4: all elements of a rand array are random, in every dimension and for
// dynamic arrays and queues. An unconstrained size does not change.
class C;
  rand bit [7:0] f [2][3];
  rand bit [7:0] d [];
  rand bit [7:0] q [$];
  rand bit [7:0] e [];
  constraint kf { foreach (f[i, j]) f[i][j] == 10 * i + j + 1; }
  constraint kd { foreach (d[i]) d[i] == i + 40; }
  constraint kq { foreach (q[i]) q[i] == i + 50; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.d = new [3];
    p.q.push_back(0);
    p.q.push_back(0);
    ok = p.randomize();
    $display("ok=%0d", ok);
    foreach (p.f[i, j]) $display("f[%0d][%0d]=%0d", i, j, p.f[i][j]);
    $display("d size=%0d", p.d.size());
    foreach (p.d[i]) $display("d[%0d]=%0d", i, p.d[i]);
    $display("q size=%0d", p.q.size());
    foreach (p.q[i]) $display("q[%0d]=%0d", i, p.q[i]);
    $display("e size=%0d", p.e.size());
  end
endmodule
