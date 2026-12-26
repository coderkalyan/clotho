// 18.4.2, 18.6.3: a static randc variable has one sequence, which a call made by a
// hook of another call advances as well: each call takes one value of it. Eight
// outer calls, each with one nested call, take all 16 values.
class Item;
  static randc bit [3:0] id;
endclass

class Box;
  rand Item a = new, b = new;
  Item other = new;
  bit [15:0] seen;
  int ok;
  function void pre_randomize();
    ok += other.randomize();
    seen[Item::id] = 1;
  endfunction
endclass

module top;
  Box x = new;
  int ok;

  initial begin
    repeat (8) begin
      ok += x.randomize();
      x.seen[Item::id] = 1;
    end
    $display("ok=%0d nested=%0d seen=%h", ok, x.ok, x.seen);
  end
endmodule
