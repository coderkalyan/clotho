// 18.6.2: every pre_randomize(), of the object and of its random members, runs
// before any new value is computed, and every post_randomize() runs after all
// new values are assigned.
typedef class Parent;

class Child;
  Parent up;
  rand bit [7:0] v;
  bit [7:0] lim;
  int old_v, saw_x;
  function void pre_randomize();
    old_v = v;
    lim = 6;
  endfunction
  function void post_randomize();
    saw_x = up.x;
  endfunction
endclass

class Parent;
  rand Child c = new;
  rand bit [7:0] x;
  bit [7:0] lim;
  int old_x, saw_v;
  constraint k { x == c.lim; c.v == lim; }
  function void pre_randomize();
    old_x = x;
    lim = 7;
  endfunction
  function void post_randomize();
    saw_v = c.v;
  endfunction
endclass

module top;
  Parent p = new;
  int ok;

  initial begin
    p.c.up = p;
    p.x = 100;
    p.c.v = 101;
    ok = p.randomize();
    $display("ok=%0d x=%0d v=%0d", ok, p.x, p.c.v);
    $display("pre saw x=%0d v=%0d", p.old_x, p.c.old_v);
    $display("post saw x=%0d v=%0d", p.c.saw_x, p.saw_v);
  end
endmodule
