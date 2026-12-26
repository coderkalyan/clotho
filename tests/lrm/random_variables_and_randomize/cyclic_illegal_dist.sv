// dist may not be applied to a randc variable.
module t;
  class C;
    randc bit [1:0] x;
    constraint weights { x dist { 0 := 1, 1 := 3 }; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
