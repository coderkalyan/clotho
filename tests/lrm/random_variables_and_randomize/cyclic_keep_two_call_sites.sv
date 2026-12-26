// The same inline constraint at two calls is no change: the cycle continues.
module t;
  class C;
    randc bit [1:0] x;
  endclass

  C c;
  int v[6];
  bit [3:0] seen0, seen1;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      for (int i = 0; i < 6; i += 2) begin
        void'(c.randomize() with { x < 3; });
        v[i] = c.x;
        void'(c.randomize() with { x < 3; });
        v[i + 1] = c.x;
      end
      seen0 = '0;
      seen1 = '0;
      for (int i = 0; i < 3; i++) begin
        seen0[v[i]] = 1;
        seen1[v[i + 3]] = 1;
      end
      if (seen0 != 4'b0111 || seen1 != 4'b0111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
