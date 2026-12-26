// A randc variable may not come after "before" in a solve...before constraint.
module t;
  class C;
    rand bit [1:0] x, y;
    randc bit [1:0] z;
    constraint order { solve x before y, z; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
