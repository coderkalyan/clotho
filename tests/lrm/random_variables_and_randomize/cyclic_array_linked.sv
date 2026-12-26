// Four randc elements that must all differ over four values. An assignment of
// unused values exists in every call of a cycle (a Latin rectangle can always
// be extended), so no call fails and no element repeats a value.
module t;
  class C;
    randc bit [1:0] a[4];
    constraint differ {
      foreach (a[i]) foreach (a[j]) (i < j) -> (a[i] != a[j]);
    }
  endclass

  C c;
  bit [3:0] in_call;
  bit [3:0] seen[4];
  bit solved = 1, differ_ok = 1, cycle_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      for (int i = 0; i < 4; i++) seen[i] = '0;
      repeat (4) begin
        if (!c.randomize()) solved = 0;
        in_call = '0;
        for (int i = 0; i < 4; i++) begin
          in_call[c.a[i]] = 1;
          seen[i][c.a[i]] = 1;
        end
        if (in_call != 4'b1111) differ_ok = 0;
      end
      for (int i = 0; i < 4; i++)
        if (seen[i] != 4'b1111) cycle_ok = 0;
    end
    verdict("every call", solved);
    verdict("elements differ", differ_ok);
    verdict("cycle of each element", cycle_ok);
  end
endmodule
