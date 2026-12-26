// A new size that permits other values of a retained element is a constraint
// change and starts a new cycle of that element.
module t;
  class C;
    int n;
    randc bit [9:0] a[];
    constraint sized { a.size == n; }
    constraint below { foreach (a[i]) a[i] < a.size; }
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
      c.n = 4;
      void'(c.randomize());
      c.n = 3;
      seen = '0;
      repeat (3) begin
        void'(c.randomize());
        seen[c.a[0]] = 1;
      end
      if (seen != 4'b0111) ok = 0;
    end
    verdict("cycle of a[0]", ok);
  end
endmodule
