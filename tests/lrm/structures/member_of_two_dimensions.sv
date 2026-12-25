// 7.2, 7.4.5: a member of an element of a two-dimensional array is selected by both
// indices, constant or variable, and a write leaves every other member alone.
module t;
  typedef struct {
    logic [7:0] a;
    bit   [3:0] b;
  } st;
  st  g[2][3];
  int i, j;

  initial begin
    i = 1;
    j = 2;
    g[0][1].a = 8'ha1;
    g[i][j].b = 4'h7;
    g[1][0].a = 8'h3c;
    $display("written %h %h %h", g[0][1].a, g[1][2].b, g[i][0].a);
    $display("same element %h %h", g[0][1].b, g[1][2].a);
    $display("others %h %h", g[0][2].a, g[1][1].b);
  end
endmodule
