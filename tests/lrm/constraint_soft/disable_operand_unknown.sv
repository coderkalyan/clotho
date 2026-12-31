// The operand of `disable soft` selects no variable: an index with an x bit is an evaluation error
// (18.3; docs/lrm/1009.md).
module t;
  class C;
    rand bit [1:0] a[2];
    logic [1:0] li;
    constraint s { soft a[0] == 1; soft a[1] == 2; }
    constraint operand { disable soft a[li]; }
  endclass

  initial begin
    C c = new;
    $display("%0d", c.randomize());
  end
endmodule
