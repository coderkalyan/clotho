// 18.4.2: values that cannot satisfy the constraints are passed over, and a new
// permutation is computed when no remaining value can satisfy them.
class C;
  randc bit [3:0] c;
  constraint k { c < 10; }
endclass

module top;
  C p = new;
  bit [15:0] seen;
  int ok;

  initial begin
    for (int pass = 0; pass < 3; pass++) begin
      ok = 0;
      seen = 0;
      repeat (10) begin
        ok += p.randomize();
        seen[p.c] = 1;
      end
      $display("pass %0d: ok=%0d seen=%h", pass, ok, seen);
    end
  end
endmodule
