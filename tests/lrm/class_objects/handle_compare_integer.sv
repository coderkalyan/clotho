// 8.4: a handle is compared with a class object or null, not with 0.
class C;
  int x;
endclass

module top;
  C p;
  bit empty;
  initial begin
    empty = (p == 0);
  end
endmodule
