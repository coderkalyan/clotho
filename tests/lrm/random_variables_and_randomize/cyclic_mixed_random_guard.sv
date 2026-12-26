// A limit on y under a random condition does not limit the cycle of y. When y
// is 3, x is chosen so that the condition is false.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint guarded { x == 0 -> y < 3; }
  endclass

  C c;
  bit [3:0] seen;
  bit solved = 1, holds = 1, ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (4) begin
        if (!c.randomize()) solved = 0;
        if (c.x == 0 && c.y == 3) holds = 0;
        seen[c.y] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("every call", solved);
    verdict("constraint", holds);
    verdict("cycle of y", ok);
  end
endmodule
