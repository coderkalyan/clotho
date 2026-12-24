// 18.8: rand_mode() on one array element acts on that element only, and without
// an index on all of them. The second line tells which elements changed in 20
// calls. A correct simulator fails with probability below 1e-190.
class C;
  rand int a [4];
endclass

module top;
  C p = new;
  int old [4];
  bit changed [4];
  int ok;

  task show(string tag);
    $display("%s: modes %0d %0d %0d %0d", tag, p.a[0].rand_mode(),
             p.a[1].rand_mode(), p.a[2].rand_mode(), p.a[3].rand_mode());
  endtask

  initial begin
    p.a[2].rand_mode(0);
    show("a[2] off");
    repeat (20) begin
      old = p.a;
      ok += p.randomize();
      foreach (old[i]) if (p.a[i] != old[i]) changed[i] = 1;
    end
    $display("ok=%0d changed %0d %0d %0d %0d", ok, changed[0], changed[1],
             changed[2], changed[3]);
    p.a.rand_mode(0);
    show("a off");
    p.a[3].rand_mode(1);
    show("a[3] on");
    p.a.rand_mode(1);
    show("a on");
  end
endmodule
