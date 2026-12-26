// An element that randomize() removes loses its cycle. An element added later
// at the same index starts a new one.
module t;
  class C;
    int n;
    randc bit [1:0] a[];
    constraint sized { a.size == n; }
  endclass

  C c;
  bit [3:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      c = new;
      c.n = 2;
      repeat (2) void'(c.randomize());
      c.n = 1;
      void'(c.randomize());
      c.n = 2;
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        seen[c.a[1]] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle of a[1]", ok);
  end
endmodule
