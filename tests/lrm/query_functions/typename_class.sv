// 20.6.1 f: a class handle is named by its declared class, with the scope that
// defines it.
package p;
  class C;
    int a;
  endclass
  class D extends C;
    int b;
  endclass
endpackage

module top;
  p::C h;
  p::D d;
  initial begin
    d = new;
    h = d;
    $display("base handle: %s", $typename(h));
    $display("derived handle: %s", $typename(d));
  end
endmodule
