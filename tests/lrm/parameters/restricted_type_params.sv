// 6.20.3: a type parameter may be restricted to enum, struct, union or class types.
package p;
  typedef enum logic [1:0] {A, B} e_t;
  typedef struct {int a; byte b;} s_t;
  typedef union packed {logic [4:0] x; logic [4:0] y;} u_t;
  class C;
    int n = 9;
  endclass
endpackage
module m #(type enum E, type struct S, type union U = p::u_t, parameter type class K = p::C);
  K k;
  task show();
    k = new;
    $display("%0d %0d %0d %0d", $bits(E), $bits(S), $bits(U), k.n);
  endtask
endmodule
module top;
  m #(p::e_t, p::s_t) u();
  initial u.show();
endmodule
