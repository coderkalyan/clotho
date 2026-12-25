// 20.6.1 a, f: the prefix of a user-defined type is the package that defines it,
// not the scope that imports it. A resolved typedef leaves no prefix.
package p;
  typedef struct {int x;} item_t;
  typedef bit [9:1] word;
endpackage

module top;
  import p::*;
  item_t v;
  word   w;
  initial begin
    $display("struct: %s", $typename(v));
    $display("vector: %s", $typename(w));
  end
endmodule
