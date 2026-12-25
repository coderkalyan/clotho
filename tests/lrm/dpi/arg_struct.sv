// 35.5.6: an unpacked struct built of permitted types is a permitted argument.
module t;
  typedef struct {
    int id;
    real level;
    bit [3:0] nib [2:0];
  } rec_t;
  import "DPI-C" function void imp_rec(input rec_t i, output rec_t o);
  export "DPI-C" function exp_rec;
  function void exp_rec(input rec_t i, output rec_t o);
    o = i;
    o.id = i.id + 1;
    o.nib[2] = i.nib[0];
  endfunction
  rec_t a, b;
  initial begin
    a.id = 7;
    a.level = 1.5;
    a.nib[2] = 4'h2;
    a.nib[1] = 4'h1;
    a.nib[0] = 4'hC;
    exp_rec(a, b);
    $display("a %0d %0.1f %h %h %h", a.id, a.level, a.nib[2], a.nib[1], a.nib[0]);
    $display("b %0d %0.1f %h %h %h", b.id, b.level, b.nib[2], b.nib[1], b.nib[0]);
  end
endmodule
