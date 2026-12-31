// disable soft takes a variable, not the expression of the soft constraint to discard.
module t;
  class C;
    rand bit [1:0] x;
    constraint a { soft x == 1; }
    constraint b { disable soft x == 1; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
