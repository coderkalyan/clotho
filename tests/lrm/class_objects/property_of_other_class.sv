// 8.5, 23.9: a method cannot use the property of an unrelated class by its plain
// name. That class comes first, so the order of declaration is not at fault.
module top;
  class B;
    int z = 42;
  endclass

  class A;
    function int f();
      return z;
    endfunction
  endclass

  A a;
  B b;
  initial begin
    b = new;
    a = new;
  end
endmodule
