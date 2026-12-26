// With the rand variable inactive, its value is a constant and the constraint
// limits the cycle of the randc variable.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint greater { x > y; }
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
    c.x.rand_mode(0);
    c.x = 2;
    repeat (50) begin
      seen = '0;
      repeat (2) begin
        if (!c.randomize()) solved = 0;
        seen[c.y] = 1;
      end
      if (seen != 4'b0011) ok = 0;
    end
    verdict("every call", solved);
    verdict("cycle of y", ok);
  end
endmodule
