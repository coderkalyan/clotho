// 18.6.2, 18.5.8: a hook may randomize a member of the object being randomized.
// That is a separate call, so the member gets its hooks for it, and the call in
// progress still randomizes the member and calls its hooks. A correct simulator
// fails with probability 2 * 2**-640.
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
  rand Child c = new;
  rand int x;
  int ok_pre, ok_post;
  int nested_v;
  bit outer_changed_v;
  function void pre_randomize();
    ok_pre += c.randomize();
    nested_v = c.v;
  endfunction
  function void post_randomize();
    if (c.v != nested_v) outer_changed_v = 1;
    ok_post += c.randomize();
  endfunction
endclass

module top;
  Parent p = new;
  int ok, old_x;
  bit changed_x;

  initial begin
    repeat (20) begin
      old_x = p.x;
      ok += p.randomize();
      if (p.x != old_x) changed_x = 1;
    end
    $display("ok=%0d in pre=%0d in post=%0d", ok, p.ok_pre, p.ok_post);
    $display("outer call changed: x=%0d c.v=%0d", changed_x, p.outer_changed_v);
    $display("hooks of c: pre=%0d post=%0d", p.c.pre, p.c.post);
  end
endmodule
