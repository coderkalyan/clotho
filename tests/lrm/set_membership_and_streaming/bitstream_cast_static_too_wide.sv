// 6.24.3: the object holds 8 bits, its static property not among them, and a shortint takes 16.
module top;
  class C;
    static byte s = 5;
    byte b = 6;
  endclass

  C c = new;
  shortint y;

  initial y = shortint'(c);
endmodule
