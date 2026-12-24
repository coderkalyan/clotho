// 8.4: classes with the same members are still not assignment compatible.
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
    a = b;
  end
endmodule
