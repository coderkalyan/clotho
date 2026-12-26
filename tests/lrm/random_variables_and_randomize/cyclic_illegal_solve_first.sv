// A randc variable may not come first in a solve...before constraint.
module t;
  class C;
    randc bit [1:0] x;
    rand bit [1:0] y;
    constraint order { solve x before y; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
