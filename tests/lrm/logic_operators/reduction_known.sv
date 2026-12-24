// 11.4.9, Table 11-19: the reduction operators on known operands.
module t;
  logic [3:0] v[4] = '{4'b0000, 4'b1111, 4'b0110, 4'b1000};
  logic [3:0] a;
  initial
    for (int i = 0; i < 4; i++) begin
      a = v[i];
      $display("%b: & %b ~& %b | %b ~| %b ^ %b ~^ %b ^~ %b", a, &a, ~&a, |a, ~|a, ^a, ~^a, ^~a);
    end
endmodule
