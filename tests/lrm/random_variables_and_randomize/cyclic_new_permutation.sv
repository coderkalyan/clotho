// Each cycle uses a new random permutation: all 6 orders of 3 values occur
// in 300 cycles.
module t;
  class C;
    randc bit [9:0] x;
    constraint three { x < 3; }
  endclass

  C c;
  int v0, v1;
  bit [8:0] orders;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (300) begin
      void'(c.randomize());
      v0 = c.x;
      void'(c.randomize());
      v1 = c.x;
      void'(c.randomize());
      orders[v0 * 3 + v1] = 1;
    end
    // Bits 0, 4 and 8 would be orders that start with a repeated value.
    verdict("all orders", orders == 9'b0_1110_1110);
  end
endmodule
