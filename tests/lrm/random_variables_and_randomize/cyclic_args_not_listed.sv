// randomize(x) and randomize(null) treat the randc variable y as a state
// variable: y keeps its value and its cycle does not advance.
module t;
  class C;
    randc bit [9:0] y;
    rand bit [3:0] x;
    constraint four { y < 4; }
  endclass

  C c;
  bit [9:0] old;
  bit [3:0] seen;
  bit kept_x = 1, kept_null = 1, ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        seen[c.y] = 1;
        old = c.y;
        void'(c.randomize(x));
        if (c.y != old) kept_x = 0;
        void'(c.randomize(null));
        if (c.y != old) kept_null = 0;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("randomize(x) keeps y", kept_x);
    verdict("randomize(null) keeps y", kept_null);
    verdict("cycle of y", ok);
  end
endmodule
