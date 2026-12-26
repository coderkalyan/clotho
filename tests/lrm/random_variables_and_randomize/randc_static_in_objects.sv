// 18.4.2, 18.6.3: a static randc variable is one variable with one sequence, so
// a call advances it once, however many objects of its class the call reaches,
// the starting object and objects of a derived class included. A call that
// reaches none does not advance it. In each line the variable is randomized 16
// times and takes all 16 values.
class Item;
  static randc bit [3:0] id;
endclass

class Special extends Item;
endclass

class Box;
  rand Item a = new;
  rand Item b = new;
  rand Special c = new;
endclass

class Crate extends Item;
  rand Item inner = new;
endclass

module top;
  Box x = new;
  Crate y = new;
  bit [15:0] seen;
  int ok;

  initial begin
    for (int pass = 0; pass < 2; pass++) begin
      ok = 0;
      seen = 0;
      repeat (8) begin
        ok += x.randomize();
        seen[Item::id] = 1;
        ok += y.randomize();
        seen[Item::id] = 1;
      end
      $display("pass %0d: ok=%0d seen=%h", pass, ok, seen);
    end

    x.rand_mode(0);
    ok = 0;
    seen = 0;
    repeat (16) begin
      ok += y.randomize();
      seen[Item::id] = 1;
      ok += x.randomize();
    end
    $display("box reaches none: ok=%0d seen=%h", ok, seen);
  end
endmodule
