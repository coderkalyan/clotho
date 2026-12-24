// The legal counterpart of illegal_class_property: the property is written procedurally.
module top;
  class C;
    logic x;
  endclass
  C c = new;
  logic a;
  initial begin
    a = 1'b1;
    c.x = a;
    $display("x=%b", c.x);
  end
endmodule
