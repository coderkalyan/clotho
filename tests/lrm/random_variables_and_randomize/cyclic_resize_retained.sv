// When randomize() enlarges a randc array, a retained element continues its
// cycle and a new element starts one.
module t;
  class C;
    int n;
    randc bit [1:0] a[];
    constraint sized { a.size == n; }
  endclass

  C c;
  bit [3:0] seen0, seen1;
  bit retained_ok = 1, added_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      c = new;
      seen0 = '0;
      seen1 = '0;
      c.n = 1;
      repeat (2) begin
        void'(c.randomize());
        seen0[c.a[0]] = 1;
      end
      c.n = 2;
      repeat (2) begin
        void'(c.randomize());
        seen0[c.a[0]] = 1;
        seen1[c.a[1]] = 1;
      end
      if (seen0 != 4'b1111) retained_ok = 0;
      if ($countones(seen1) != 2) added_ok = 0;
    end
    verdict("retained element", retained_ok);
    verdict("new element", added_ok);
  end
endmodule
