// 7.4.5: writing a whole structure to a nonexistent element does nothing.
module test;
  typedef struct {
    integer x;
    integer y;
  } rec_t;
  rec_t d[];
  rec_t r;
  integer i;
  function void show(string label);
    $display("%s %0d: %0d %0d, %0d %0d", label, d.size(), d[0].x, d[0].y, d[1].x, d[1].y);
  endfunction
  initial begin
    d = '{'{0, 0}, '{1, 10}};
    r = '{5, 6};
    i = 7;
    d[i] = r;
    show("high");
    i = -1;
    d[i] = r;
    show("negative");
    i = 'x;
    d[i] = r;
    show("unknown");
  end
endmodule
