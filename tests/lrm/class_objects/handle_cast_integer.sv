// 8.28 b): a handle cannot be cast onto another data type.
class C;
  int x;
endclass

module top;
  C p;
  longint address;
  initial begin
    p = new;
    address = longint'(p);
  end
endmodule
