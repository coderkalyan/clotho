// A static property that a ref port shares (23.3.3.2) keeps its declaration initializer,
// which calls a function that uses a handle (8.9, 25.9).
interface bus;
  int n = 4;
endinterface

package p;
  virtual bus v;
  function int get();
    return v == null ? 3 : v.n;
  endfunction
  class item;
    static int s = get();
  endclass
endpackage

module child (
    ref int r
);
  initial begin
    $display("start %0d", r);
    #2 r = p::get();
  end
endmodule

module top;
  bus b();
  child u(p::item::s);
  initial begin
    #1 p::v = b;
    #2 $display("shared %0d", p::item::s);
  end
endmodule
