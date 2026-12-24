// 6.18: enum, struct and union types have forward declarations too, and the form
// without a keyword stands for any type.
module t;
  typedef enum E;
  typedef struct S;
  typedef union U;
  typedef T;

  typedef enum {A, B = 4} E;
  typedef struct { int a; } S;
  typedef union { int i; int j; } U;
  typedef shortint T;

  typedef enum E;
  typedef struct S;
  typedef union U;
  typedef T;

  E e;
  S s;
  U u;
  T x;
  initial begin
    e = B;
    s.a = 5;
    u.i = 6;
    $display("enum %0d", e);
    $display("struct %0d", s.a);
    $display("union %0d", u.i);
    $display("any %0d", $bits(x));
  end
endmodule
