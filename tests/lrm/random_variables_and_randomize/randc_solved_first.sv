// 18.4.2: randc variables are solved before rand variables, so a rand variable
// tied to c follows the cycle of c and does not break it.
class C;
  randc bit [3:0] c;
  rand bit [7:0] r;
  constraint tie { r[3:0] == c; }
endclass

module top;
  C p = new;
  bit [15:0] seen;
  int ok, broken;

  initial begin
    repeat (16) begin
      ok += p.randomize();
      seen[p.c] = 1;
      if (p.r[3:0] != p.c) broken++;
    end
    $display("ok=%0d seen=%h broken=%0d", ok, seen, broken);
  end
endmodule
