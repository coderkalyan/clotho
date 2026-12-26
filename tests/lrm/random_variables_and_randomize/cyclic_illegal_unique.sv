// A randc variable may not appear in a unique constraint.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint differ { unique { x, y }; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
