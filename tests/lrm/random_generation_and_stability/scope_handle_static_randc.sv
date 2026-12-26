// 18.12, 18.4.2, 18.6.3: a static randc variable has one sequence, and a
// std::randomize() call that reaches it through two objects takes one value of it,
// so 16 calls take all 16 values.
class Item;
  static randc bit [3:0] id;
endclass

module top;
  Item a = new, b = new;
  bit [15:0] seen;
  int ok;

  initial begin
    repeat (16) begin
      ok += std::randomize(a, b);
      seen[Item::id] = 1;
    end
    $display("ok=%0d seen=%h", ok, seen);
  end
endmodule
