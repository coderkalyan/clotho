// 7.5, 7.5.1: unpacked structure elements, one member an array: each member starts at its
// type's default, is written by itself, and is copied and padded by new[].
module test;
  typedef struct {
    int a;
    logic [7:0] b[2];
  } rec_t;
  rec_t d[];
  rec_t e[];
  initial begin
    d = new[2];
    $display("new %0d %h %h", d[1].a, d[1].b[0], d[1].b[1]);
    d[0].a = 3;
    d[1].b[1] = 8'hab;
    $display("d[0] %0d %h %h", d[0].a, d[0].b[0], d[0].b[1]);
    $display("d[1] %0d %h %h", d[1].a, d[1].b[0], d[1].b[1]);
    e = new[3](d);
    d[0].a = 9;
    d[1].b[1] = 8'hcd;
    $display("copy %0d %h %h", e[0].a, e[1].b[0], e[1].b[1]);
    $display("padding %0d %h %h", e[2].a, e[2].b[0], e[2].b[1]);
  end
endmodule
