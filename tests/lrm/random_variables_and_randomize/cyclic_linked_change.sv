// A change of the constraint on y also restarts x, which is linked to y.
// Right after the change x can therefore repeat its last value (probability
// at least 2/9 per run).
module t;
  class C;
    randc bit [1:0] x, y;
    int limit;
    constraint differ { x != y; }
    constraint on_y { y < limit; }
  endclass

  C c;
  bit [1:0] before_change;
  bit repeated;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (200) begin
      c = new;
      c.limit = 4;
      void'(c.randomize());
      before_change = c.x;
      c.limit = 3;
      void'(c.randomize());
      if (c.x == before_change) repeated = 1;
    end
    verdict("x restarts", repeated);
  end
endmodule
