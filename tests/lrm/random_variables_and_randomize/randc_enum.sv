// 18.3, 18.4.2: a randc enum cycles through its named constants, not through
// the values of its base type.
typedef enum {A = 1, B = 5, C = 9, D = 20, E = 33} sparse_e;

class P;
  randc sparse_e e;
endclass

module top;
  P p = new;
  bit [63:0] seen;
  int ok;

  initial begin
    for (int pass = 0; pass < 4; pass++) begin
      ok = 0;
      seen = 0;
      repeat (5) begin
        ok += p.randomize();
        seen[p.e] = 1;
      end
      $display("pass %0d: ok=%0d seen=%h", pass, ok, seen);
    end
  end
endmodule
