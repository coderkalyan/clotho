// 9.2.2.2.1: a static method called through the class scope operator is
// analyzed as a normal function.
module top;
  int v = 1, y;

  class C;
    static function int get();
      return v;
    endfunction
  endclass

  always_comb y = C::get();

  initial begin
    #1 v = 5;
    #1 $display("v changed: y=%0d", y);
  end
endmodule
