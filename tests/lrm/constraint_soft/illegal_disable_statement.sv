// disable soft is a constraint, not a statement: it cannot stand in procedural code.
module t;
  class C;
    rand bit [1:0] x;
    constraint a { soft x == 1; }
  endclass

  C c;
  initial begin
    c = new;
    disable soft c.x;
    $display("%0d", c.randomize());
  end
endmodule
