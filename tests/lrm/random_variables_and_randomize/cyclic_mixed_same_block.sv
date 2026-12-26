// A constraint on the randc variable alone limits its cycle even when the same
// block also relates it to a rand variable.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint both { y < 3; x > y; }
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
