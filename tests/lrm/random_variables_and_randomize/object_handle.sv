// 18.4: the variables and constraints of an object in a rand handle are solved
// together with those of the containing object, and the handle does not change.
// An object in a handle that is not rand is state.
class Child;
  rand bit [7:0] v;
  constraint small_v { v < 100; }
endclass

class Parent;
  rand Child c = new;
  rand Child none;
  Child plain = new;
  rand bit [7:0] x;
  constraint link { x == c.v; }
endclass

module top;
  Parent p = new;
  Child saved;
  int ok;

  initial begin
    saved = p.c;
    p.plain.v = 7;
    ok = p.randomize() with { x >= 99; };
    $display("ok=%0d x=%0d c.v=%0d", ok, p.x, p.c.v);
    $display("same handle %b, still null %b", p.c == saved, p.none == null);
    $display("plain.v=%0d", p.plain.v);
    ok = p.randomize() with { plain.v == 8; };
    $display("plain.v as target: ok=%0d plain.v=%0d", ok, p.plain.v);
  end
endmodule
