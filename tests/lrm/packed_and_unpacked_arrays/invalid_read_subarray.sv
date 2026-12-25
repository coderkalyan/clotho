module top;
  logic [3:0] m [2][2][2] = '{'{'{4'h1, 4'h2}, '{4'h3, 4'h4}},
                             '{'{4'h5, 4'h6}, '{4'h7, 4'h8}}};
  int n [2][2][2] = '{'{'{1, 2}, '{3, 4}}, '{'{5, 6}, '{7, 8}}};
  logic [3:0] t [2] = '{4'h9, 4'h9};
  int u [2] = '{9, 9};
  int i;
  initial begin
    i = 2;
    t = m[0][i];
    u = n[0][i];
    $display("4-state %h %h", t[0], t[1]);
    $display("2-state %0d %0d", u[0], u[1]);
    $display("element of it %h %0d", m[0][i][0], n[0][i][0]);
  end
endmodule
