// 8.8, footnote 23: the source of a shallow copy shall be an object handle.
class C;
  int x;
endclass

module top;
  C c;
  int n;
  initial begin
    c = new n;
  end
endmodule
