// a = new[2](a) keeps the cycle of the copied element.
module t;
  class C;
    randc bit [1:0] a[];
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
      c.a = new[1];
      seen = '0;
      repeat (2) begin
        void'(c.randomize());
        seen[c.a[0]] = 1;
      end
      c.a = new[2](c.a);
      repeat (2) begin
        void'(c.randomize());
        seen[c.a[0]] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle of a[0]", ok);
  end
endmodule
