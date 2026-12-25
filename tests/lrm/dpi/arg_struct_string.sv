// 35.5.6, H.8.10.1: a struct argument can have a string member.
module t;
  typedef struct {int id; string tag;} rec_t;
  import "DPI-C" function void imp_rec(input rec_t i, output rec_t o);
  export "DPI-C" function exp_rec;
  function void exp_rec(input rec_t i, output rec_t o);
    o.id = i.id + 1;
    o.tag = {i.tag, "!"};
  endfunction
  rec_t a, b;
  initial begin
    a.id = 7;
    a.tag = "seven";
    exp_rec(a, b);
    $display("a %0d %s", a.id, a.tag);
    $display("b %0d %s", b.id, b.tag);
  end
endmodule
