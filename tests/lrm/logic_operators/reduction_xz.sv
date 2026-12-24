// 11.4.9, Tables 11-16 to 11-18: a 0 decides &, a 1 decides |, and any other x or
// z bit makes the result x, never z.
module t;
  logic [3:0] v[4] = '{4'bx0z1, 4'b11z1, 4'b00z0, 4'b01x0};
  logic [3:0] a;
  initial
    for (int i = 0; i < 4; i++) begin
      a = v[i];
      $display("%b: & %b ~& %b | %b ~| %b ^ %b ~^ %b", a, &a, ~&a, |a, ~|a, ^a, ~^a);
    end
endmodule
