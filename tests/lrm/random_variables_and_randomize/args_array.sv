// 18.11, 18.8: an unpacked array argument makes all of its elements random for
// the call, although the array is not declared rand or an element is inactive.
// The mode of that element is as before once the call returns.
class C;
  int a [3];
  rand int r [3];
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize(a) with { foreach (a[i]) a[i] == i + 60; };
    $display("not rand: ok=%0d %0d %0d %0d", ok, p.a[0], p.a[1], p.a[2]);
    p.r[1].rand_mode(0);
    ok = p.randomize(r) with { foreach (r[i]) r[i] == i + 70; };
    $display("inactive element: ok=%0d %0d %0d %0d", ok, p.r[0], p.r[1], p.r[2]);
    $display("modes %0d %0d %0d", p.r[0].rand_mode(), p.r[1].rand_mode(),
             p.r[2].rand_mode());
  end
endmodule
