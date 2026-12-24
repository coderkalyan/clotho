// 18.8: rand_mode() on a member of an unpacked structure acts on that member
// only, and without a member on all of them. The second line tells which members
// changed in 20 calls. A correct simulator fails with probability 2**-640.
typedef struct {
  rand int a;
  rand int b;
} pair_t;

class C;
  rand pair_t s;
endclass

module top;
  C p = new;
  int ok, old_a, old_b;
  bit changed_a, changed_b;

  task show(string tag);
    $display("%s: modes %0d %0d", tag, p.s.a.rand_mode(), p.s.b.rand_mode());
  endtask

  initial begin
    p.s.a.rand_mode(0);
    show("s.a off");
    repeat (20) begin
      old_a = p.s.a;
      old_b = p.s.b;
      ok += p.randomize();
      if (p.s.a != old_a) changed_a = 1;
      if (p.s.b != old_b) changed_b = 1;
    end
    $display("ok=%0d changed %0d %0d", ok, changed_a, changed_b);
    p.s.rand_mode(0);
    show("s off");
    p.s.b.rand_mode(1);
    show("s.b on");
    p.s.rand_mode(1);
    show("s on");
  end
endmodule
