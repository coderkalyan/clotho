// A false condition on state removes `disable soft`, with the error of its operand, also one
// inside a condition on random variables (18.5.12).
module t;
  class C;
    rand bit [1:0] a[2];
    rand bit g;
    int i = 5;
    bit on;
    constraint s { soft a[0] == 1; soft a[1] == 2; }
    constraint operand { if (on) disable soft a[i]; }
    constraint nested { if (g) { if (on) disable soft a[i]; } else { on -> disable soft a[i]; } }
  endclass

  initial begin
    C c = new;
    $display("%0d", c.randomize());
    $display("%0d %0d", c.a[0], c.a[1]);
  end
endmodule
