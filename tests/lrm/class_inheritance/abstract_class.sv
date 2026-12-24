// 8.21, 8.22: an abstract class has a constructor, properties and methods for its
// subclasses, and its variables hold their objects. It needs no pure virtual method.
module t;
  virtual class Named;
    string name;
    function new(string name);
      this.name = name;
    endfunction
    pure virtual function int area();
    function void show();
      $display("%s %0d", name, area());
    endfunction
  endclass

  class Square extends Named;
    int side;
    function new(int side);
      super.new("square");
      this.side = side;
    endfunction
    function int area();
      return side * side;
    endfunction
  endclass

  virtual class Shape;
    int side = 3;
  endclass

  class Plain extends Shape;
  endclass

  initial begin
    Named n;
    Square q;
    Shape s;
    Plain p;
    q = new(3);
    n = q;
    n.show();
    $display("area %0d", n.area());
    p = new;
    s = p;
    $display("plain %0d", s.side);
  end
endmodule
