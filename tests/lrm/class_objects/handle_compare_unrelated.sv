// 8.4: of two compared objects, one shall be assignment compatible with the
// other.
class A;
  int x;
endclass

class B;
  int x;
endclass

module top;
  A a;
  B b;
  bit same;
  initial begin
    same = (a == b);
  end
endmodule
