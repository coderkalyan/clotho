// 26.3: importing an enumeration type does not import its literals; those come by their own names.
package p;
  typedef enum { FALSE, TRUE } bool_t;
endpackage

package q;
  typedef enum { ORIGINAL, FALSE } teeth_t;
endpackage

module type_only;
  import p::*;
  import q::teeth_t;
  teeth_t t;
  initial begin
    t = q::FALSE;
    $display("type only: q::FALSE %0d, FALSE %0d", t, FALSE);
  end
endmodule

module type_and_literal;
  import p::*;
  import q::teeth_t, q::FALSE;
  teeth_t t;
  initial begin
    #1;
    t = FALSE;
    $display("type and literal: FALSE %0d", t);
  end
endmodule

module top;
  type_only u1();
  type_and_literal u2();
endmodule
