// A type of a package matches itself in whatever scope it is imported.
package p;
  typedef struct {int A;} t;
endpackage
module sub #(parameter type OTHER = int);
  import p::t;
  localparam bit same = type(OTHER) == type(t);
endmodule
module top;
  import p::t;
  typedef struct {int A;} local_t;
  sub #(.OTHER(t)) s1();
  sub #(.OTHER(local_t)) s2();
  initial begin
    $display("package %b", s1.same);
    $display("local %b", s2.same);
  end
endmodule
