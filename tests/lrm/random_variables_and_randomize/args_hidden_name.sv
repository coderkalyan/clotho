// An argument of randomize() is the property of that name in the class of the handle:
// the one a derived class declares hides the inherited one (8.14, 18.11), which super
// and a base class handle still reach (8.15). For each call, the line tells which of
// the two changed in 20 calls. A correct simulator fails with probability below 2**-600.
class Base;
  rand int x;
endclass

class Derived extends Base;
  rand int x;
  function int bare();
    return randomize(x);
  endfunction
  function int on_super();
    return super.randomize(x);
  endfunction
endclass

class Last extends Derived;
endclass

`define TRY(label, call) \
  ok = 0; near = 0; far = 0; \
  repeat (20) begin \
    old_near = d.x; old_far = b.x; \
    ok += call; \
    if (d.x != old_near) near = 1; \
    if (b.x != old_far) far = 1; \
  end \
  $display("%s: ok=%0d derived=%0d base=%0d", label, ok, near, far);

module top;
  Last l = new;
  Derived d = l;
  Base b = l;
  int ok, old_near, old_far;
  bit near, far;

  initial begin
    `TRY("handle of a later class", l.randomize(x))
    `TRY("handle", d.randomize(x))
    `TRY("bare", l.bare())
    `TRY("base handle", b.randomize(x))
    `TRY("super", l.on_super())
  end
endmodule
