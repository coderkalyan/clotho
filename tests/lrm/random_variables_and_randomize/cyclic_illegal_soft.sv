// A soft constraint may not be specified for a randc variable.
module t;
  class C;
    randc bit [1:0] x;
    constraint deflt { soft x == 1; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
