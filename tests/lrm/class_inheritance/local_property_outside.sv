// 8.18: a local property is not available outside its class.
module t;
  class Base;
    local int hidden = 1;
  endclass

  initial begin
    Base b;
    int n;
    b = new;
    n = b.hidden;
  end
endmodule
