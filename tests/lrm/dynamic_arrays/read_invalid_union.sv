// 7.4.5, Table 7-1: a nonexistent unpacked union element reads the value given for the
// type of the first member.
module test;
  typedef union {
    logic [3:0] a;
    int b;
  } u_t;
  u_t d[];
  u_t u;
  int i;
  initial begin
    d = new[1];
    d[0].a = 4'd5;
    u.a = 4'd0;
    i = 1;
    u = d[i];
    $display("%b", u.a);
  end
endmodule
