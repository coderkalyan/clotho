// A soft constraint may not reference a randc variable in a dist weight.
module t;
  class C;
    rand bit x;
    randc bit [1:0] y;
    constraint deflt { soft x dist { 0 := y, 1 := 1 }; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
