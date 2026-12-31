// An array that appears only in the conditions of soft constraints, also as the condition of an else
// branch, does not appear in the soft constraints. disable soft on it discards none of them
// (18.5.13.2, the example with c_1).
module t;
  class C;
    rand bit g[2];
    rand bit [1:0] a[2];
    constraint c {
      foreach (g[i])
        if (g[i]) soft a[i] == 1;
        else soft a[i] == 2;
      disable soft g;
    }
  endclass

  C c;
  bit failed, wrong_if, wrong_else;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 2; i++) begin
        if (c.g[i] == 1 && c.a[i] != 1) wrong_if = 1;
        if (c.g[i] == 0 && c.a[i] != 2) wrong_else = 1;
      end
    end
    verdict("calls", !failed);
    verdict("if", !wrong_if);
    verdict("else", !wrong_else);
  end
endmodule
