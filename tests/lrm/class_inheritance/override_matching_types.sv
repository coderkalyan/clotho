// 8.20, 6.22.1: an override may spell a type differently when the types match.
module t;
  typedef logic [15:0] word_t;
  typedef int count_t;

  class Base;
    virtual function int f(byte a, integer b, word_t c);
      return 1;
    endfunction
  endclass

  class Derived extends Base;
    virtual function count_t f(bit signed [7:0] a, logic signed [31:0] b, logic [15:0] c);
      return a + b + c;
    endfunction
  endclass

  initial begin
    Base b;
    Derived d;
    d = new;
    b = d;
    $display("%0d", b.f(8'sd1, 20, 16'd300));
  end
endmodule
