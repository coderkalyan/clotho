// 11.4.13, 8.4: inside compares handles with ==, so each member of the set and
// the left operand shall be assignment compatible one way or the other.
class A;
  int x;
endclass

class B;
  int x;
endclass

module top;
  A a;
  B b;
  bit found;
  initial begin
    found = a inside {null, b};
  end
endmodule
