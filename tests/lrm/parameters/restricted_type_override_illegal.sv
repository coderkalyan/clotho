// 6.20.3: an override shall conform to the basic data type of a restricted type parameter.
package p;
  typedef struct {int a;} s_t;
endpackage
module m #(type struct S = p::s_t);
endmodule
module top;
  m #(.S(int)) u();
endmodule
