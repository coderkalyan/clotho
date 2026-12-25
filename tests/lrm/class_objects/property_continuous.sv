// 6.21: a non-static class property shall not be written by a continuous
// assignment.
class C;
  int x;
endclass

module top;
  C c = new;
  assign c.x = 1;
endmodule
