// %p prints a null interface class handle as null.
module top;
  interface class Shape;
    pure virtual function int area();
  endclass
  Shape h;
  initial $display("%p", h);
endmodule
