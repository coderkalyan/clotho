// dist may not be applied to an expression that contains a randc variable.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint weights { x + y dist { 0 := 1, 3 := 1 }; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
