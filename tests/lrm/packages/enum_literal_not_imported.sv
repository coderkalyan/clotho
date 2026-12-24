// 26.3: an explicit import of an enumeration type leaves its literals undefined.
package q;
  typedef enum { ORIGINAL, FALSE } teeth_t;
endpackage

module top;
  import q::teeth_t;
  teeth_t t;
  initial t = ORIGINAL;
endmodule
