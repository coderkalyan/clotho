// 18.8: a rand handle of an interface class type is a random variable of the
// class that declares it, so it has a mode. rand_mode(0) takes the object out of
// the call and does not change the modes inside it. A correct simulator fails
// with probability 2 * 2**-640.
interface class Drawn;
endclass

class Item implements Drawn;
  rand int v;
endclass

class Holder;
  rand Drawn h;
  rand int x;
endclass

module top;
  Holder p = new;
  Item a = new;
  int ok, old;
  bit changed;

  initial begin
    p.h = a;
    a.v = 7;
    p.h.rand_mode(0);
    $display("modes: h=%0d v=%0d", p.h.rand_mode(), a.v.rand_mode());
    repeat (20) begin
      old = p.x;
      ok += p.randomize();
      if (p.x != old) changed = 1;
    end
    $display("off: ok=%0d v=%0d x changed=%0d", ok, a.v, changed);

    p.h.rand_mode(1);
    ok = 0;
    changed = 0;
    repeat (20) begin
      old = a.v;
      ok += p.randomize();
      if (a.v != old) changed = 1;
    end
    $display("on: ok=%0d v changed=%0d", ok, changed);
  end
endmodule
