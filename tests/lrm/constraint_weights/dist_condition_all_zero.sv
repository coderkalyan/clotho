// If all weights of a dist under a random condition are 0, no value satisfies it, so the condition
// is false and the call succeeds (18.5.3, 18.5.6).
module t;
  class C;
    rand bit g, x;
    int w;
    constraint c { if (g) x dist {0 := w, 1 := w}; }
  endclass

  C c;

  function automatic void check(C h, int w);
    bit seen[2];
    bit failed;
    h.w = w;
    repeat (200)
      if (h.randomize() == 1) seen[h.g] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("w=%0d: g is", w);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endfunction

  initial begin
    c = new;
    check(c, 0);
    check(c, 1);
  end
endmodule
