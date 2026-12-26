// 18.11, 18.6.2: the arguments are the complete set of random variables, so the
// object behind a rand handle that is not listed is state: it keeps its values
// and its hooks do not run. A listed handle has its object randomized. A correct
// simulator fails with probability 2 * 2**-640.
class Child;
  rand int v;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  rand int x;
  rand Child c = new;
endclass

module top;
  Parent p = new;
  int ok, old_x, old_v;
  bit changed_x, changed_v;

  initial begin
    repeat (20) begin
      old_x = p.x;
      old_v = p.c.v;
      ok += p.randomize(x);
      if (p.x != old_x) changed_x = 1;
      if (p.c.v != old_v) changed_v = 1;
    end
    $display("x listed: ok=%0d x=%0d c.v=%0d pre=%0d post=%0d", ok, changed_x,
             changed_v, p.c.pre, p.c.post);
    ok = 0;
    changed_x = 0;
    changed_v = 0;
    repeat (20) begin
      old_x = p.x;
      old_v = p.c.v;
      ok += p.randomize(c);
      if (p.x != old_x) changed_x = 1;
      if (p.c.v != old_v) changed_v = 1;
    end
    $display("c listed: ok=%0d x=%0d c.v=%0d pre=%0d post=%0d", ok, changed_x,
             changed_v, p.c.pre, p.c.post);
  end
endmodule
