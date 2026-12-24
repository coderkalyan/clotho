// 18.11, 18.3: an enum property that is not declared rand is an active random
// variable when it is an argument, so it too gets only named constants.
typedef enum bit [2:0] {A = 3'd1, B = 3'd4} ab_e;

class C;
  ab_e e;
endclass

module top;
  C p = new;
  int ok, outside_set;

  initial begin
    repeat (40) begin
      ok += p.randomize(e);
      if (p.e != A && p.e != B) outside_set++;
    end
    $display("ok=%0d outside=%0d", ok, outside_set);
    ok = p.randomize(e) with { e != A; e != B; };
    $display("neither: ok=%0d", ok);
  end
endmodule
