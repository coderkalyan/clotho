// 7.12.2, 11.4.4: elements wider than 64 bits are compared in full, signed ones as signed.
module top;
  logic [99:0] u[$] = '{100'h2_0000_0000_0000_0001,
                        100'h0_0000_0000_0000_0009,
                        100'h1_0000_0000_0000_0005};
  logic signed [99:0] s[$] = '{100'sd5,
                               -100'sd1180591620717411303424,
                               100'sd1180591620717411303424,
                               -100'sd5};
  initial begin
    u.sort();
    foreach (u[i]) $display("unsigned sort %0h", u[i]);
    s.sort();
    foreach (s[i]) $display("signed sort %0d", s[i]);
    s.rsort();
    foreach (s[i]) $display("signed rsort %0d", s[i]);
  end
endmodule
