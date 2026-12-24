// 18.4.2: the permutation is recomputed when the constraints on the variable
// change, so a value already used in this iteration can be asked for again.
class C;
  randc bit [3:0] c;
endclass

module top;
  C p = new;
  bit [3:0] used;
  int first, again, same;

  initial begin
    repeat (8) begin
      first += p.randomize();
      used = p.c;
      again += p.randomize() with { c == used; };
      if (p.c == used) same++;
    end
    $display("first=%0d again=%0d same=%0d", first, again, same);
  end
endmodule
