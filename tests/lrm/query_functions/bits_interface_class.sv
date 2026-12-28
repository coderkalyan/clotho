// 20.6.2: $bits shall not be used on an object of an interface class type.
module top;
  interface class Shape;
    pure virtual function int area();
  endclass
  Shape h;
  int n;
  initial n = $bits(h);
endmodule
