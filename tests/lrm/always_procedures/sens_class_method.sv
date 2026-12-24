// 9.2.2.2.1: a method call of a class object adds only its argument expressions
// to the list, not what the method body reads.
module top;
  int g, a, y;

  class C;
    function int add(int x);
      return x + g;
    endfunction
  endclass

  C obj = new;

  always_comb y = obj.add(a);

  initial begin
    #1 g = 5;
    #1 $display("g changed: y=%0d", y);
    a = 1;
    #1 $display("a changed: y=%0d", y);
  end
endmodule
