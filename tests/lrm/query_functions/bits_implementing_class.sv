// 20.6.2: $bits accepts an object of a class that implements an interface class.
interface class Shape;
  pure virtual function int area();
endclass

class Square implements Shape;
  int side;
  virtual function int area();
    return side * side;
  endfunction
endclass

module top;
  Square sq;
  Shape  sh;
  initial begin
    sq = new;
    sh = sq;
    $display("%0d", $bits(sq));
  end
endmodule
