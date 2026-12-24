// 6.20.3: a class does not conform to the basic data type interface class.
package p;
  interface class I;
  endclass
  class C;
  endclass
endpackage
module m #(type interface class T = p::I);
endmodule
module top;
  m #(p::C) u();
endmodule
