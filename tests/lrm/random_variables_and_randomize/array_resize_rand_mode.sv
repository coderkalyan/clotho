// 18.4: when randomize() or new resizes a dynamic array or queue, each retained
// element keeps its rand_mode and each new element is active.
class C;
  int n;
  rand bit [7:0] d [];
  rand bit [7:0] q [$];
  constraint sizes { d.size == n; q.size == n; }
endclass

module top;
  C p = new;
  int ok;

  task show(string tag);
    $display("%s", tag);
    $write("  d modes");
    foreach (p.d[i]) $write(" %0d", p.d[i].rand_mode());
    $write("\n  q modes");
    foreach (p.q[i]) $write(" %0d", p.q[i].rand_mode());
    $write("\n");
  endtask

  initial begin
    p.d = new [3];
    repeat (3) p.q.push_back(0);
    p.d[1] = 42;
    p.q[1] = 43;
    p.d[1].rand_mode(0);
    p.q[1].rand_mode(0);
    p.n = 4;
    ok = p.randomize();
    show("randomize grows");
    $display("  ok=%0d d[1]=%0d q[1]=%0d", ok, p.d[1], p.q[1]);
    p.d = new [5] (p.d);
    show("new grows d");
    p.n = 1;
    ok = p.randomize();
    p.n = 2;
    ok += p.randomize();
    show("shrunk and grown");
    $display("  ok=%0d", ok);
  end
endmodule
