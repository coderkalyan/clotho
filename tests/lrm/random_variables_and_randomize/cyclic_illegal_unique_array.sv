// The elements of a randc array are randc variables, so the array may not
// appear in a unique constraint.
module t;
  class C;
    randc bit [1:0] a[3];
    constraint differ { unique { a }; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
