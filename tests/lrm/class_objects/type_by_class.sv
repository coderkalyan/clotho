// 8.5: a data type of a class is reached through the class name.
class C;
  typedef byte T;
  T x;
endclass

module top;
  C v = new;
  int n;
  initial begin
    n = C::T'(3.45);
    $display("%0d", n);
  end
endmodule
