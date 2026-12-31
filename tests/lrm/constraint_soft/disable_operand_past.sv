// The operand of `disable soft` selects no variable: an index past the end is an evaluation error
// (18.5.7.1, 18.5.12; docs/lrm/1009.md).
module t;
  class C;
    rand bit [1:0] a[2];
    int i = 5;
    constraint s { soft a[0] == 1; soft a[1] == 2; }
    constraint operand { disable soft a[i]; }
  endclass

  initial begin
    C c = new;
    $display("%0d", c.randomize());
  end
endmodule
