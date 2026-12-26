// When the randc variables are chosen and a rand variable then has no solution,
// the chosen values count as used. The failed third call uses up a value of y:
// the first three successful calls differ, and the fourth starts a new cycle,
// which repeats an earlier value with probability 3/4.
module t;
  class C;
    randc bit [1:0] y;
    rand bit z;
  endclass

  C c;
  bit [3:0] seen;
  bit fails = 1, three_ok = 1, repeated;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      c = new;
      seen = '0;
      repeat (2) begin
        void'(c.randomize());
        seen[c.y] = 1;
      end
      if (c.randomize() with { z > 1; }) fails = 0;
      void'(c.randomize());
      seen[c.y] = 1;
      if ($countones(seen) != 3) three_ok = 0;
      void'(c.randomize());
      if (seen[c.y]) repeated = 1;
    end
    verdict("call fails", fails);
    verdict("first three", three_ok);
    verdict("new cycle", repeated);
  end
endmodule
