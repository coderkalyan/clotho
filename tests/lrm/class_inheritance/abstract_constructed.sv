// 8.21: an object of an abstract class shall not be constructed directly, even if the
// class has no pure virtual method.
module t;
  virtual class Shape;
    int side = 3;
  endclass

  initial begin
    Shape s;
    s = new;
  end
endmodule
