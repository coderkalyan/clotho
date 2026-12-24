// 10.4: any singular variable can be the target, including ones that hold no vector.
module top;
  class C;
    int x;
  endclass

  real r;
  string s;
  C h, obj;

  initial begin
    obj = new;
    obj.x = 4;
    r = 1.5;
    s = "old";
    r <= 2.5;
    s <= "new";
    h <= obj;
    $display("before r=%0.1f s=%s null=%b", r, s, h == null);
    #1;
    $display("after r=%0.1f s=%s null=%b", r, s, h == null);
    $display("same object %b", h == obj);
  end
endmodule
