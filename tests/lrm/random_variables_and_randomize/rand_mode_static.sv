// 18.8: the rand_mode of a static random variable is static: it holds for every
// instance, those created later included. Turning off all variables of one
// object therefore turns it off everywhere, but not the other variables.
class C;
  static rand int s;
  rand int x;
endclass

module top;
  C a = new;
  C b = new;
  C late;
  int ok;

  initial begin
    a.s.rand_mode(0);
    late = new;
    $display("off: a=%0d b=%0d late=%0d", a.s.rand_mode(), b.s.rand_mode(),
             late.s.rand_mode());
    C::s = 42;
    ok = b.randomize();
    $display("value kept: ok=%0d s=%0d", ok, C::s);
    b.s.rand_mode(1);
    $display("on: a=%0d b=%0d late=%0d", a.s.rand_mode(), b.s.rand_mode(),
             late.s.rand_mode());
    a.rand_mode(0);
    $display("a off: b.s=%0d b.x=%0d", b.s.rand_mode(), b.x.rand_mode());
  end
endmodule
