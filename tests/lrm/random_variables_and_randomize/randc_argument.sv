// 18.11: naming a randc variable as an argument leaves it cyclic, and a call
// that does not name it treats it as state: it neither changes nor advances.
class C;
  randc bit [3:0] c;
  rand bit [7:0] r;
endclass

module top;
  C p = new;
  bit [15:0] seen;
  bit [3:0] last;
  int ok, changed;

  initial begin
    repeat (16) begin
      ok += p.randomize(c);
      seen[p.c] = 1;
      last = p.c;
      ok += p.randomize(r);
      if (p.c != last) changed++;
    end
    $display("ok=%0d seen=%h changed=%0d", ok, seen, changed);
  end
endmodule
