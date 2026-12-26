// When a randc variable has no permitted value, the call fails and no randc
// variable advances: y still takes four different values in the four
// successful calls.
module t;
  class C;
    randc bit [1:0] x, y;
  endclass

  C c;
  bit [3:0] seen;
  bit fails = 1, ok = 1;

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
      if (c.randomize() with { x > 3; }) fails = 0;
      repeat (2) begin
        void'(c.randomize());
        seen[c.y] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("call fails", fails);
    verdict("cycle of y", ok);
  end
endmodule
