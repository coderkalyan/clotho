// [A +%- B] is a range of B percent around A. The tolerance is truncated for an integral
// A, and the bounds are swapped for a negative one (11.4.13).
module t;
  class P;
    rand bit signed [4:0] x;

    function void show(string name);
      bit seen[32];
      int bad = 0;
      repeat (1000) if (this.randomize() == 1) seen[x + 16] = 1; else bad++;
      $write("%s failed: %0d\n", name, bad);
      $write("%s:", name);
      foreach (seen[i]) if (seen[i]) $write(" %0d", i - 16);
      $write("\n");
    endfunction
  endclass

  class Positive extends P;
    constraint c { x inside {[7 +%- 25]}; }
  endclass

  class Negative extends P;
    constraint c { x inside {[-7 +%- 25]}; }
  endclass

  Positive p;
  Negative n;

  initial begin
    p = new;
    n = new;
    p.show("around 7");
    n.show("around -7");
  end
endmodule
