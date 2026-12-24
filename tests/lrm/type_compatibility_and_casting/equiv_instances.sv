// Two instances share the types they take from a package, the compilation unit or a parameter,
// and their own packed structs are still equivalent, which arrays of them need to be assigned.
package p1;
  typedef struct {int A;} t_1;
endpackage
typedef struct {int A;} t_2;
module sub();
  import p1::t_1;
  parameter type t_3 = int;
  parameter type t_4 = int;
  typedef struct packed {int A;} t_7;
  t_1 v1;
  t_2 v2;
  t_3 v3;
  t_4 v4;
  t_7 a7 [2];
endmodule
module top;
  typedef struct {int A;} t_6;
  sub #(.t_3(t_6)) s1 ();
  sub #(.t_3(t_6)) s2 ();
  initial begin
    s2.v1.A = 1;
    s2.v2.A = 2;
    s2.v3.A = 3;
    s2.v4 = 4;
    s2.a7[1].A = 7;
    s1.v1 = s2.v1;
    s1.v2 = s2.v2;
    s1.v3 = s2.v3;
    s1.v4 = s2.v4;
    s1.a7 = s2.a7;
    $display("package %0d", s1.v1.A);
    $display("unit %0d", s1.v2.A);
    $display("parameter %0d %0d", s1.v3.A, s1.v4);
    $display("packed %0d", s1.a7[1].A);
  end
endmodule
