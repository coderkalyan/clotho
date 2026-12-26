// The restriction on soft also holds in an inline constraint.
module t;
  class C;
    randc bit [1:0] x;
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize() with { soft x == 1; });
    $display("done");
  end
endmodule
