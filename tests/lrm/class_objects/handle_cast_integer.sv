// 6.24.3: a cast of a handle converts the members of the object, 32 bits here, which do not fill a longint.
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
