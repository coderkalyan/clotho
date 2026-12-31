// The operand of `disable soft` selects no variable: it is an error also under a condition on random
// variables (docs/lrm/1009.md).
module t;
  class C;
    rand bit [1:0] a[2];
    rand bit g;
    int i = 5;
    constraint s { soft a[0] == 1; soft a[1] == 2; }
    constraint operand { if (g) disable soft a[i]; }
  endclass

  initial begin
    C c = new;
    $display("%0d", c.randomize());
  end
endmodule
