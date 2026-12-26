// randomize(v) makes a nonrandom property random, but not random-cyclic: some
// group of 4 calls repeats a value (each group does with probability 29/32).
module t;
  class C;
    randc bit [1:0] y;
    bit [1:0] v;
  endclass

  C c;
  bit [3:0] seen;
  bit repeated;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (4) begin
        void'(c.randomize(v));
        if (seen[c.v]) repeated = 1;
        seen[c.v] = 1;
      end
    end
    verdict("v repeats", repeated);
  end
endmodule
