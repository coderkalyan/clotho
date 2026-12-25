// 18.4, 8.26: a rand handle whose type is an interface class refers to an object
// like any other. The object's random variables are randomized with the object
// that contains the handle, although the interface class declares none. A correct
// simulator fails with probability 2**-640.
interface class Drawn;
endclass

class Item implements Drawn;
  rand int v;
  int plain;
endclass

class Holder;
  rand Drawn h;
endclass

module top;
  Holder p = new;
  Item a = new;
  int ok, old;
  bit changed;

  initial begin
    p.h = a;
    a.plain = 5;
    repeat (20) begin
      old = a.v;
      ok += p.randomize();
      if (a.v != old) changed = 1;
    end
    $display("ok=%0d v changed=%0d plain=%0d", ok, changed, a.plain);
  end
endmodule
