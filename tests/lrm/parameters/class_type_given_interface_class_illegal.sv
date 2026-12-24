// 6.20.3: an interface class does not conform to the basic data type class.
package p;
  interface class I;
  endclass
  class C;
  endclass
endpackage
module m #(type class T = p::C);
endmodule
module top;
  m #(p::I) u();
endmodule
