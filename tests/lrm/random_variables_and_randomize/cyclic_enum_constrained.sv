// Under a constraint a randc enum variable still takes named constants only.
module t;
  typedef enum bit [3:0] { A = 1, B = 4, D = 9, E = 14 } sparse_e;

  class C;
    randc sparse_e e;
    constraint not_b { e != B; }
  endclass

  C c;
  bit [15:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (3) begin
        void'(c.randomize());
        seen[c.e] = 1;
      end
      // Bits 1, 9 and 14.
      if (seen != 16'h4202) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
