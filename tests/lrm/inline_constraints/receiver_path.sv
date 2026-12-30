// A name that begins with the receiver of the call is a name of the object randomized,
// whatever the receiver is written as, also after pre_randomize() has changed what the
// receiver refers to (18.6.2, 18.7, 18.7.1).
module t;
  class C;
    static C mine[1], theirs;
    static bit swap;
    rand bit [7:0] x;
    rand bit [7:0] q[$];
    bit [7:0] lim;
    C next;
    function void pre_randomize();
      if (swap) mine[0] = theirs;
    endfunction
  endclass

  class Holder;
    C h;
    function int run();
      return this.h.randomize() with { h.x == 8; local::this.h.lim == 0; };
    endfunction
  endclass

  C c, spare;
  Holder holder;
  int k, ret;

  initial begin
    c = new;
    ret = c.randomize() with { c.x == 5; local::c.q.size() == 3; };
    $display("handle: %0d %0d %0d", ret, c.x, c.q.size());
    ret = c.randomize() with { c.q.size() == 2; foreach (c.q[i]) c.q[i] == 4; };
    $display("elements: %0d %0d %0d %0d", ret, c.q.size(), c.q[0], c.q[1]);
    holder = new;
    holder.h = new;
    ret = holder.run();
    $display("this: %0d %0d", ret, holder.h.x);
    C::mine[0] = new;
    spare = new;
    C::theirs = spare;
    spare.lim = 99;
    C::mine[0].lim = 7;
    c = C::mine[0];
    C::swap = 1;
    k = 0;
    ret = C::mine[k].randomize() with { C::mine[k].x == C::mine[k].lim; };
    $display("swapped: %0d %0d %0d", ret, c.x, spare.x);
  end
endmodule
