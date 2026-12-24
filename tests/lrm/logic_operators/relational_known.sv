// 11.4.4, Table 11-8: <, >, <= and >=, in that order, for a value below, equal to
// and above the right operand.
module t;
  logic        [3:0] u[3] = '{4'd2, 4'd3, 4'd4};
  logic signed [3:0] s[3] = '{-4'sd2, -4'sd1, 4'sd1};
  real               r[3] = '{2.25, 2.5, 2.75};
  logic [99:0] w[3] = '{100'h0FFFFFFFFFFFFFFFFFFFFFFFF,
                        100'h1000000000000000000000000,
                        100'h1000000000000000000000001};
  initial begin
    for (int i = 0; i < 3; i++)
      $display("unsigned %0d, 3: %b%b%b%b", u[i], u[i] < u[1], u[i] > u[1], u[i] <= u[1], u[i] >= u[1]);
    for (int i = 0; i < 3; i++)
      $display("signed %0d, -1: %b%b%b%b", s[i], s[i] < s[1], s[i] > s[1], s[i] <= s[1], s[i] >= s[1]);
    for (int i = 0; i < 3; i++)
      $display("real %0.2f, 2.50: %b%b%b%b", r[i], r[i] < r[1], r[i] > r[1], r[i] <= r[1], r[i] >= r[1]);
    for (int i = 0; i < 3; i++)
      $display("wide %h: %b%b%b%b", w[i], w[i] < w[1], w[i] > w[1], w[i] <= w[1], w[i] >= w[1]);
  end
endmodule
