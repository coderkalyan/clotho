// The arguments of randomize() name properties of the object, those it inherits
// included (8.13, 18.11). For each form of call, the line tells whether x, another
// inherited variable and a variable of the derived class changed in 20 calls, and
// whether x was always in the range that the calls with constraints ask for. A
// correct simulator fails with probability below 2**-130.
typedef class Leaf;

class Root;
  rand int x;
  rand int held;
  static rand int s;
  function int of_leaf(Leaf o);
    return o.randomize(x);
  endfunction
  function int of_leaf_with(Leaf o);
    return o.randomize(x) with { x inside {[100:199]}; };
  endfunction
endclass

class Mid extends Root;
endclass

class Leaf extends Mid;
  rand int y;
  function int bare();
    return randomize(x);
  endfunction
  function int bare_with();
    return randomize(x) with { x inside {[100:199]}; };
  endfunction
  function int on_this();
    return this.randomize(x);
  endfunction
  function int on_this_with();
    return this.randomize(x) with { x inside {[100:199]}; };
  endfunction
  function int on_super();
    return super.randomize(x);
  endfunction
  function int on_super_with();
    return super.randomize(x) with { x inside {[100:199]}; };
  endfunction
  // The argument is the property, not the formal of the same name (18.11).
  function int named_like_formal(int x);
    return randomize(x) with { x inside {[100:199]}; };
  endfunction
  function int with_own();
    return randomize(y, x) with { x inside {[100:199]}; };
  endfunction
  extern function int outside();
endclass

function int Leaf::outside();
  return randomize(x) with { x inside {[100:199]}; };
endfunction

class Outer;
  class Inner extends Root;
    rand int y;
    function int f();
      return randomize(x) with { x inside {[100:199]}; };
    endfunction
  endclass
endclass

class Sized #(int W = 8);
  rand bit [W-1:0] x, held;
endclass

class Resized #(int V = 8) extends Sized#(16);
  rand bit [V-1:0] y;
  function int f();
    return randomize(x);
  endfunction
endclass

class Mixin #(type P = Root) extends P;
  rand int y;
  function int f();
    return randomize(x);
  endfunction
endclass

class Guarded;
  protected rand int x;
  rand int held;
  function int value();
    return x;
  endfunction
endclass

class Open extends Guarded;
  rand int y;
  function int f();
    return randomize(x);
  endfunction
  function int f_with();
    return randomize(x) with { x inside {[100:199]}; };
  endfunction
endclass

`define TRY(label, X, HELD, Y, call) \
  ok = 0; cx = 0; ch = 0; cy = 0; in_range = 1; \
  repeat (20) begin \
    old_x = X; old_held = HELD; old_y = Y; \
    ok += call; \
    if (X != old_x) cx = 1; \
    if (HELD != old_held) ch = 1; \
    if (Y != old_y) cy = 1; \
    if (!(X inside {[100:199]})) in_range = 0; \
  end \
  $display("%s: ok=%0d x=%0d held=%0d y=%0d range=%0d", label, ok, cx, ch, cy, in_range);

module top;
  Leaf o = new;
  Root r = new;
  Outer::Inner n = new;
  Resized#(8) z = new;
  Mixin#(Root) m = new;
  Open g = new;
  int ok, old_x, old_held, old_y;
  bit cx, ch, cy, in_range;

  initial begin
    `TRY("handle with", o.x, o.held, o.y, o.randomize(x) with { x inside {[100:199]}; })
    `TRY("base method", o.x, o.held, o.y, r.of_leaf(o))
    `TRY("base method with", o.x, o.held, o.y, r.of_leaf_with(o))
    `TRY("bare", o.x, o.held, o.y, o.bare())
    `TRY("bare with", o.x, o.held, o.y, o.bare_with())
    `TRY("this", o.x, o.held, o.y, o.on_this())
    `TRY("this with", o.x, o.held, o.y, o.on_this_with())
    `TRY("super", o.x, o.held, o.y, o.on_super())
    `TRY("super with", o.x, o.held, o.y, o.on_super_with())
    `TRY("formal", o.x, o.held, o.y, o.named_like_formal(7))
    `TRY("own and inherited", o.x, o.held, o.y, o.with_own())
    `TRY("extern", o.x, o.held, o.y, o.outside())
    `TRY("nested", n.x, n.held, n.y, n.f())
    `TRY("parameterized base", int'(z.x), int'(z.held), int'(z.y), z.f())
    `TRY("type parameter base", m.x, m.held, m.y, m.f())
    `TRY("protected", g.value(), g.held, g.y, g.f())
    `TRY("protected with", g.value(), g.held, g.y, g.f_with())
    `TRY("static", Root::s, o.x, o.y, o.randomize(s))
    `TRY("static with", Root::s, o.x, o.y, o.randomize(s) with { y == y; })
  end
endmodule
