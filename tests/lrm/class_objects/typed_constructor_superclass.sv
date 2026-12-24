// 8.8: the type constructed shall be assignment compatible with the target; a
// superclass is not.
class C;
  int x;
endclass

class D extends C;
  int y;
endclass

module top;
  D d;
  initial begin
    d = C::new;
  end
endmodule
