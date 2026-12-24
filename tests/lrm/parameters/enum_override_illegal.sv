// 6.20.2: an override shall be assignment compatible with the declared type; an int is not, for an enum.
package p;
  typedef enum {RED, GREEN} color_t;
endpackage
module m #(parameter p::color_t C = p::RED);
endmodule
module top;
  m #(1) u();
endmodule
