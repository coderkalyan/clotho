// 18.6.2, 18.5.8: pre_randomize() runs before new values are computed, so the set
// of objects follows the handles the hooks leave, also one of an object whose hook
// has run. A correct simulator fails with probability below 2**-640.
typedef class Root;

class Leaf;
  rand int v;
endclass

class Mid;
  Root root;
  function void pre_randomize();
    root.a = root.fresh;
  endfunction
endclass

class Root;
  rand Leaf a;
  rand Mid m = new;
  Leaf old = new, fresh = new;
endclass

module top;
  Root r = new;
  int ok;
  bit old_changed, fresh_changed;

  initial begin
    r.m.root = r;
    repeat (20) begin
      r.a = r.old;
      r.old.v = 3;
      r.fresh.v = 0;
      ok += r.randomize();
      if (r.old.v != 3) old_changed = 1;
      if (r.fresh.v != 0) fresh_changed = 1;
    end
    $display("ok=%0d old=%0d new=%0d", ok, old_changed, fresh_changed);
  end
endmodule
