module top;
  logic [7:0] m [0:3] = '{8'h11, 8'h22, 8'h33, 8'h44};
  logic [7:0] t [2];
  logic [63:0] at [3] = '{64'h0000_0001_0000_0001,
                          64'hFFFF_FFFF_0000_0001,
                          64'hxxxx_xxxx_0000_0001};
  longint neg;
  int k;
  initial begin
    neg = 64'hFFFF_FFFF_0000_0001;
    $display("valid %h", m[64'd1]);
    $display("negative %h", m[neg]);
    for (k = 0; k < 3; k++) begin
      $display("read %h", m[at[k]]);
      t = m[at[k] +: 2];
      $display("slice %h %h", t[0], t[1]);
      m[at[k]] = 8'hEE;
      $display("blocking %h %h %h %h", m[0], m[1], m[2], m[3]);
      m[at[k]] <= 8'hEE;
      #1;
      $display("nonblocking %h %h %h %h", m[0], m[1], m[2], m[3]);
      t = '{8'hEE, 8'hEE};
      m[at[k] +: 2] = t;
      $display("slice write %h %h %h %h", m[0], m[1], m[2], m[3]);
    end
  end
endmodule
