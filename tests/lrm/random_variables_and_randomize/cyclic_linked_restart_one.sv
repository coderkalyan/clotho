// When no pair of unused values fits, one variable starts a new cycle and the
// other keeps its own. After x took 0 and 1 and y took 2 and 3, the third pair
// is 2 3 (y restarts) or 0 1 (x restarts), each with probability 1/2.
module t;
  class C;
    randc bit [1:0] x, y;
    constraint less { x < y; }
  endclass

  C c;
  int x0, y0, x1, y1;
  bit two_ok = 1, third_ok = 1;
  bit x_restarted, y_restarted;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (500) begin
      c = new;
      void'(c.randomize());
      x0 = c.x;
      y0 = c.y;
      void'(c.randomize());
      x1 = c.x;
      y1 = c.y;
      if (x0 == x1 || y0 == y1) two_ok = 0;
      void'(c.randomize());
      if (x0 + x1 == 1 && y0 + y1 == 5) begin
        if (c.x == 2 && c.y == 3) y_restarted = 1;
        else if (c.x == 0 && c.y == 1) x_restarted = 1;
        else third_ok = 0;
      end
    end
    verdict("first two pairs", two_ok);
    verdict("third pair", third_ok);
    verdict("x restarts in some runs", x_restarted);
    verdict("y restarts in some runs", y_restarted);
  end
endmodule
