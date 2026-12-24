// 8.5: a data type cannot be reached through a class handle.
class C;
  typedef byte T;
  T x;
endclass

module top;
  C v = new;
  int n;
  initial begin
    n = (v.T)'(3.45);
  end
endmodule
