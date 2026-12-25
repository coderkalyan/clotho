// 11.2.2, 11.4.5: a struct element is an operand of == and != and is compared with a
// variable member by member.
module top;
  typedef struct {
    int a;
    byte b;
  } pair_t;
  pair_t t[int];
  pair_t s, d;
  initial begin
    t[1] = '{5, 8'd6};
    s = '{5, 8'd6};
    d = '{5, 8'd7};
    $display("same == %0d != %0d", t[1] == s, t[1] != s);
    $display("last member == %0d != %0d", t[1] == d, t[1] != d);
  end
endmodule
