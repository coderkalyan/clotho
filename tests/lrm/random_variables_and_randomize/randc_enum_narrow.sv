// 18.3, 18.4.2: a randc enum with a narrow base type cycles through its named
// constants only, although all values of the base type would fit in a cycle.
typedef enum bit [2:0] {A = 3'd0, B = 3'd2, C = 3'd5, D = 3'd7} gaps_e;

class P;
  randc gaps_e e;
endclass

module top;
  P p = new;
  bit [7:0] seen;
  int ok, outside_set, complete;

  initial begin
    repeat (20) begin
      seen = 0;
      repeat (4) begin
        ok += p.randomize();
        seen[p.e] = 1;
        if (p.e != A && p.e != B && p.e != C && p.e != D) outside_set++;
      end
      if (seen == 8'b1010_0101) complete++;
    end
    $display("ok=%0d", ok);
    $display("outside=%0d", outside_set);
    $display("complete cycles=%0d", complete);
  end
endmodule
