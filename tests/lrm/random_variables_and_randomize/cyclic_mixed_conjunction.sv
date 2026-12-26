// A constraint that mentions a rand variable is set aside as a whole while y is
// chosen, so y < 3 does not limit y here. The call that draws 3 fails.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint both { y < 3 && x > y; }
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
