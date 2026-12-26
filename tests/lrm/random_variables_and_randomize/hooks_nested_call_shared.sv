// 18.6.2, 18.5.8: a nested call made while the outer call gathers its objects, or
// while it calls their post_randomize(), is a separate call. An object that the
// outer call reaches through several handles still gets one pair of hooks from the
// outer call, and one from the nested call.
class Shared;
  rand int v;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Mid;
  rand Shared s;
  int ok;
  bit in_post;
  function void pre_randomize();
    if (!in_post) ok += s.randomize();
  endfunction
  function void post_randomize();
    if (in_post) ok += s.randomize();
  endfunction
endclass

class Top;
  rand Shared first;
  rand Mid m = new;
  rand Shared last;
endclass

module top;
  Top t = new;
  Shared shared = new;
  int ok;

  initial begin
    t.first = shared;
    t.m.s = shared;
    t.last = shared;
    for (int i = 0; i < 6; i++) begin
      t.m.in_post = i >= 3;
      ok = t.randomize();
      $display("ok=%0d nested ok=%0d pre=%0d post=%0d", ok, t.m.ok, shared.pre,
               shared.post);
    end
  end
endmodule
