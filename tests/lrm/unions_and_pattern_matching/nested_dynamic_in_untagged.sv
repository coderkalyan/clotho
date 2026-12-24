module test;
  typedef struct { int id; int d []; } record_t;
  union { int n; record_t r; } u;
endmodule
