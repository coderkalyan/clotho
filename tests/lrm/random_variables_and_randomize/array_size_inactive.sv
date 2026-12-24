// 18.8, 18.4: a dynamic array made inactive as a whole is treated as if it were
// not declared rand, so its size is state. Making its elements inactive one by
// one leaves the size random.
class C;
  rand int a [];
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.a = new [3];
    p.a.rand_mode(0);
    ok = p.randomize() with { a.size == 5; };
    $display("array off: ok=%0d size=%0d", ok, p.a.size());
    p.a.rand_mode(1);
    ok = p.randomize() with { a.size == 5; };
    $display("array on: ok=%0d size=%0d", ok, p.a.size());
    p.rand_mode(0);
    ok = p.randomize() with { a.size == 4; };
    $display("object off: ok=%0d size=%0d", ok, p.a.size());
    p.rand_mode(1);
    foreach (p.a[i]) p.a[i].rand_mode(0);
    ok = p.randomize() with { a.size == 6; };
    $display("elements off: ok=%0d size=%0d", ok, p.a.size());
  end
endmodule
