// A range of real values cannot have the := operator.
module t;
  class C;
    rand real r;
    constraint c { r dist {[1.0:2.0] := 1}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
