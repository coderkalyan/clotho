// 7.2, 7.4.5: selects of elements and members can be chained to any depth, with
// variable indices, and end in a bit-select.
module t;
  typedef struct {
    int         v;
    logic [7:0] b[3];
  } in_t;
  typedef struct {
    in_t e[2];
    int  k;
  } out_t;
  out_t a[3];

  initial begin
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 2; j++)
        for (int k = 0; k < 3; k++)
          a[i].e[j].b[k] = 8'(i * 32 + j * 8 + k);
    $display("%h %h %h", a[0].e[0].b[1], a[1].e[1].b[0], a[2].e[1].b[2]);
    $display("%h", a[2].e[1].b[2][3:0]);
    a[1].e[0] = a[2].e[1];
    a[1].e[0].b[0][7:4] = 4'hF;
    $display("%h %h", a[1].e[0].b[0], a[1].e[0].b[2]);
    $display("%h %h", a[1].e[1].b[0], a[2].e[1].b[0]);
  end
endmodule
