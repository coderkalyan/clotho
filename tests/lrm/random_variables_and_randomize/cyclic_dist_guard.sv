// A randc variable may be the condition of a dist on a rand variable.
module t;
  class C;
    rand bit [1:0] x;
    randc bit y;
    constraint guarded { y == 0 -> x dist { 1 := 1, 2 := 1 }; }
  endclass

  C c;
  bit [1:0] seen;
  bit holds = 1, ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (2) begin
        void'(c.randomize());
        if (c.y == 0 && c.x != 1 && c.x != 2) holds = 0;
        seen[c.y] = 1;
      end
      if (seen != 2'b11) ok = 0;
    end
    verdict("dist", holds);
    verdict("cycle of y", ok);
  end
endmodule
