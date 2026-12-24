// 9.2.2.2.1: a reference to a class object adds nothing to the list, neither the
// property nor the handle, nor the property of an object assigned later.
module top;
  class C;
    int v;
  endclass

  C obj = new;
  C other = new;
  int a, y;

  always_comb y = a + obj.v;

  initial begin
    #1 obj.v = 5;
    #1 $display("obj.v changed: y=%0d", y);
    other.v = 7;
    obj = other;
    #1 $display("obj changed: y=%0d", y);
    other.v = 8;
    #1 $display("other.v changed: y=%0d", y);
    a = 1;
    #1 $display("a changed: y=%0d", y);
  end
endmodule
