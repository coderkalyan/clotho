// 11.4.5: the equality operators compare class handles, not the objects, and
// accept handles of related classes and null.
module t;
  class B;
    int v = 1;
  endclass
  class D extends B;
  endclass
  B b, b2;
  D d;
  initial begin
    d = new;
    b = d;
    $display("same object: == %b != %b === %b !== %b", b == d, b != d, b === d, b !== d);
    b = new;
    b2 = new;
    $display("equal contents: == %b != %b === %b !== %b", b == b2, b != b2, b === b2, b !== b2);
    $display("object and null: == %b != %b === %b !== %b", b == null, null != b, b === null, b !== null);
    b = null;
    $display("null handle and null: == %b != %b === %b !== %b", b == null, b != null, null === b, b !== null);
  end
endmodule
