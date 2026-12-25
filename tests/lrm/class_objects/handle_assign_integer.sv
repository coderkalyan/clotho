// 8.4: a handle is assigned a class object or null, not 0.
class C;
  int x;
endclass

module top;
  C p;
  initial begin
    p = 0;
  end
endmodule
