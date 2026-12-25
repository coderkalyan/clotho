// 18.6.3: a static random variable is shared by all instances, so a call on one
// of them changes it for every one. That holds for instances of a derived class
// too. A correct simulator fails with probability 2**-639.
class C;
  static rand int s;
endclass

class Base;
  static rand int s;
endclass

class Derived extends Base;
endclass

module top;
  C a = new;
  C b = new;
  Base base = new;
  Derived d = new;
  Derived e = new;
  int ok, old, changed, different;

  initial begin
    repeat (20) begin
      old = a.s;
      ok += a.randomize();
      if (a.s != old) changed++;
      if (b.s != a.s || C::s != a.s) different++;
    end
    $display("own class: ok=%0d changed=%0d different=%0d", ok, changed > 0,
             different);
    ok = 0;
    changed = 0;
    different = 0;
    repeat (20) begin
      old = d.s;
      ok += d.randomize();
      if (d.s != old) changed++;
      if (e.s != d.s || base.s != d.s || Base::s != d.s) different++;
    end
    $display("base class: ok=%0d changed=%0d different=%0d", ok, changed > 0,
             different);
  end
endmodule
