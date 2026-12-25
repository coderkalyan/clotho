// 18.6.2, 18.5.8: a nested call made while the outer call gathers its objects is
// a separate call. An object that the outer call reaches through several handles
// still gets one pair of hooks from the outer call, and one from the nested call.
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
  function void pre_randomize();
    ok += s.randomize();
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
    repeat (3) begin
      ok = t.randomize();
      $display("ok=%0d nested ok=%0d pre=%0d post=%0d", ok, t.m.ok, shared.pre,
               shared.post);
    end
  end
endmodule
