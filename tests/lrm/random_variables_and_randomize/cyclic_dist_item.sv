// A randc variable may be a value in a dist list. With y as the only value,
// x equals the y chosen in the same call.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint only_y { x dist { y := 1 }; }
  endclass

  C c;
  bit [3:0] seen;
  bit equal = 1, ok = 1;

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
        if (c.x != c.y) equal = 0;
        seen[c.y] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("x equals y", equal);
    verdict("cycle of y", ok);
  end
endmodule
