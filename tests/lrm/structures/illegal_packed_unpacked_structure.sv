// 7.2.1: a packed structure cannot have an unpacked structure as a member,
// although all of that structure's members are integral.
module t;
  typedef struct { bit [3:0] x; bit [3:0] y; } in_t;
  struct packed { bit [3:0] a; in_t n; } s;
endmodule
