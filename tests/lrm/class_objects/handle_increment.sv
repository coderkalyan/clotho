// 8.4: arithmetic on an object handle is not allowed.
class C;
  int x;
endclass

module top;
  C p;
  initial begin
    p = new;
    p++;
  end
endmodule
