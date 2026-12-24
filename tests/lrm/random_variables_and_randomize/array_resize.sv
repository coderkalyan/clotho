// 18.4: a size constraint resizes the array first, then all of its elements,
// old and new, are randomized.
class C;
  rand bit [7:0] len;
  rand bit [7:0] d [];
  rand bit [7:0] q [$];
  constraint sizes { d.size == len; q.size == len; }
  constraint kd { foreach (d[i]) d[i] == i + 1; }
  constraint kq { foreach (q[i]) q[i] == i + 11; }
endclass

module top;
  C p = new;
  int ok;

  task show(int status);
    $display("ok=%0d len=%0d d.size=%0d q.size=%0d", status, p.len,
             p.d.size(), p.q.size());
    foreach (p.d[i]) $display("  d[%0d]=%0d q[%0d]=%0d", i, p.d[i], i, p.q[i]);
  endtask

  initial begin
    p.d = new [2];
    ok = p.randomize() with { len == 4; };
    show(ok);
    ok = p.randomize() with { len == 1; };
    show(ok);
    ok = p.randomize() with { len == 0; };
    show(ok);
  end
endmodule
