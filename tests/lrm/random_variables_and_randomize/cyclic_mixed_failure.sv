// randc variables are solved before rand variables, without regard to a
// constraint that contains both. When y takes 3, no x fits and the call fails;
// 3 counts as used, so exactly one call in four fails.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint greater { x > y; }
  endclass

  C c;
  int failures;
  bit [3:0] seen;
  bit fail_ok = 1, value_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      failures = 0;
      seen = '0;
      repeat (4) begin
        if (c.randomize()) seen[c.y] = 1;
        else failures++;
      end
      if (failures != 1) fail_ok = 0;
      if (seen != 4'b0111) value_ok = 0;
    end
    verdict("one failure in four", fail_ok);
    verdict("other values", value_ok);
  end
endmodule
