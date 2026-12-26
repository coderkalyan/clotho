// The cycle of a randc variable belongs to the object that contains it. It is
// the same cycle whether the object is randomized directly or through a rand
// handle, and it is separate from the cycles of other objects.
module t;
  class Item;
    randc bit [9:0] x;
    constraint four { x < 4; }
  endclass

  class Box;
    rand Item it;
  endclass

  Box holder;
  Item items[2];
  bit [3:0] seen[2];
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    holder = new;
    items[0] = new;
    items[1] = new;
    repeat (50) begin
      seen[0] = '0;
      seen[1] = '0;
      for (int i = 0; i < 4; i++) begin
        for (int k = 0; k < 2; k++) begin
          if (i % 2 == 0) begin
            holder.it = items[k];
            void'(holder.randomize());
          end
          else void'(items[k].randomize());
          seen[k][items[k].x] = 1;
        end
      end
      if (seen[0] != 4'b1111 || seen[1] != 4'b1111) ok = 0;
    end
    verdict("cycle of each object", ok);
  end
endmodule
