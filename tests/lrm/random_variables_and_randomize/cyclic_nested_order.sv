// A randc variable of a contained object is solved before a rand variable of
// the container: y completes its cycle and no call fails.
module t;
  class Item;
    randc bit y;
  endclass

  class Box;
    rand Item it;
    rand bit [3:0] x;
    constraint link { it.y -> x == 0; }
  endclass

  Box holder;
  bit [1:0] seen;
  bit solved = 1, ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    holder = new;
    holder.it = new;
    repeat (50) begin
      seen = '0;
      repeat (2) begin
        if (!holder.randomize()) solved = 0;
        seen[holder.it.y] = 1;
      end
      if (seen != 2'b11) ok = 0;
    end
    verdict("every call", solved);
    verdict("cycle of y", ok);
  end
endmodule
