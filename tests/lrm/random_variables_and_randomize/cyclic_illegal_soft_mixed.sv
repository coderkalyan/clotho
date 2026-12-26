// A soft constraint may not reference a randc variable next to a rand one.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint deflt { soft x == y; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
