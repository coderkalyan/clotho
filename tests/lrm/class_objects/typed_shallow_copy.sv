// 8.12: a typed constructor call cannot make a shallow copy.
class C;
  int x;
endclass

module top;
  C a, b;
  initial begin
    a = new;
    b = C::new a;
  end
endmodule
