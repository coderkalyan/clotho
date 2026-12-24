class Item;
  int v;
endclass

module top;
  typedef enum {R = 1, G = 2} two_t;
  typedef enum logic [1:0] {A = 2'b01, B = 2'b10} four_t;
  logic [7:0] l [2][2] = '{'{8'h11, 8'h22}, '{8'h33, 8'h44}};
  int n [2][2] = '{'{1, 2}, '{3, 4}};
  real r [2][2] = '{'{1.5, 2.5}, '{3.5, 4.5}};
  string s [2][2] = '{'{"a", "b"}, '{"c", "d"}};
  two_t t [2][2] = '{'{R, G}, '{G, R}};
  four_t f [2][2] = '{'{A, B}, '{B, A}};
  Item c [2][2];
  int i, j;
  initial begin
    for (i = 0; i < 2; i++)
      for (j = 0; j < 2; j++)
        c[i][j] = new;
    i = 2;
    j = -1;
    $display("logic %h %h", l[0][i], l[1][j]);
    $display("int %0d %0d", n[0][i], n[1][j]);
    $display("real %.2f %.2f", r[0][i], r[1][j]);
    $display("string [%s] [%s]", s[0][i], s[1][j]);
    $display("2-state enum %0d %0d", t[0][i], t[1][j]);
    $display("4-state enum %b %b", f[0][i], f[1][j]);
    $display("class %b %b", c[0][i] == null, c[1][j] == null);
  end
endmodule
