// 35.5.6, 7.6: a fixed-size array of structs is a permitted argument.
module t;
  typedef struct {int id; bit [3:0] nib;} rec_t;
  import "DPI-C" function void imp_recs(input rec_t a [1:0], output rec_t o [0:1]);
  export "DPI-C" function exp_recs;
  function void exp_recs(input rec_t a [1:0], output rec_t o [0:1]);
    o[0].id = a[1].id + 100;
    o[0].nib = a[0].nib;
    o[1].id = a[0].id + 100;
    o[1].nib = a[1].nib;
  endfunction
  rec_t x [0:1];
  rec_t y [0:1];
  initial begin
    x[0].id = 3;
    x[0].nib = 4'h5;
    x[1].id = 8;
    x[1].nib = 4'hA;
    exp_recs(x, y);
    $display("y0 %0d %h", y[0].id, y[0].nib);
    $display("y1 %0d %h", y[1].id, y[1].nib);
  end
endmodule
