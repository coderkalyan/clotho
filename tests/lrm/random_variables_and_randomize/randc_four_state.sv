// 18.4.2: the permutation of a 4-state randc variable holds only 2-state values.
class C;
  randc logic [3:0] c;
endclass

module top;
  C p = new;
  bit [15:0] seen;
  int ok, unknown;

  initial begin
    repeat (16) begin
      ok += p.randomize();
      if ($isunknown(p.c)) unknown++;
      else seen[p.c] = 1;
    end
    $display("ok=%0d unknown=%0d seen=%h", ok, unknown, seen);
  end
endmodule
