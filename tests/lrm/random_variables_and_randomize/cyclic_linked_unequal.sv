// Two randc variables that must differ are solved together: no call fails,
// and neither repeats a value in the first three calls, where a pair of
// unused values always exists.
module t;
  class C;
    randc bit [1:0] x, y;
    constraint differ { x != y; }
  endclass

  C c;
  bit [3:0] seen_x, seen_y;
  bit solved = 1, x_ok = 1, y_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (100) begin
      c = new;
      seen_x = '0;
      seen_y = '0;
      for (int i = 0; i < 12; i++) begin
        if (!c.randomize()) solved = 0;
        if (c.x == c.y) solved = 0;
        if (i < 3) begin
          seen_x[c.x] = 1;
          seen_y[c.y] = 1;
        end
      end
      if ($countones(seen_x) != 3) x_ok = 0;
      if ($countones(seen_y) != 3) y_ok = 0;
    end
    verdict("every call", solved);
    verdict("x", x_ok);
    verdict("y", y_ok);
  end
endmodule
