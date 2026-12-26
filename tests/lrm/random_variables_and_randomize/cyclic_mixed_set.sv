// The items of a constraint set are separate constraints: under a true state
// condition, y < 3 limits the cycle although x > y stands in the same set.
module t;
  class C;
    bit s;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint both { s -> { y < 3; x > y; } }
  endclass

  C c;
  bit [3:0] seen;
  bit solved = 1, ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.s = 1;
    repeat (50) begin
      seen = '0;
      repeat (3) begin
        if (!c.randomize()) solved = 0;
        seen[c.y] = 1;
      end
      if (seen != 4'b0111) ok = 0;
    end
    verdict("every call", solved);
    verdict("cycle of y", ok);
  end
endmodule
