// randc values come from the object's own generator: two new objects with the
// same seed give the same values, whatever else is randomized in between.
module t;
  class C;
    randc bit [15:0] x;
    constraint odd { x[0] == 1; }
  endclass

  C a, b, other;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    a = new;
    b = new;
    other = new;
    a.srandom(7);
    b.srandom(7);
    repeat (20) begin
      void'(a.randomize());
      void'(other.randomize());
      void'($urandom);
      void'(b.randomize());
      if (a.x != b.x) ok = 0;
    end
    verdict("same values", ok);
  end
endmodule
