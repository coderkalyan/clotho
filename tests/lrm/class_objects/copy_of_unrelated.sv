// 8.4, 8.12: the handle of the copy is assigned to the variable, so the class
// copied shall be assignment compatible with it.
class A;
  int x;
endclass

class B;
  int x;
endclass

module top;
  A a;
  B b;
  initial begin
    b = new;
    a = new b;
  end
endmodule
