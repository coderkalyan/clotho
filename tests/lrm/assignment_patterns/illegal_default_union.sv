// 10.9.2, 6.22.3: a default that reaches an unpacked union is assigned to the union itself, which
// takes no int; it does not go to the first member.
module top;
  typedef union { int i; bit [31:0] b; } u_t;
  struct { int n; u_t u; } s;
  initial begin
    s = '{default:0};
    $display("%0d", s.n);
  end
endmodule
