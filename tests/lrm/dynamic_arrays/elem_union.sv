// 7.5.1, 7.3: a new unpacked union element has the default of its first member.
module test;
  typedef union {
    logic [3:0] a;
    int b;
  } u_t;
  u_t d[];
  initial begin
    d = new[2];
    $display("%b", d[1].a);
    d[1].a = 4'd5;
    $display("%b %b", d[0].a, d[1].a);
  end
endmodule
