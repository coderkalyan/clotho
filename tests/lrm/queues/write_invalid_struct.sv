// 7.10.1: writing a whole struct to a nonexistent element is ignored, with a warning.
module top;
  typedef struct {
    integer x;
    integer y;
  } item_t;

  item_t q[$] = '{ '{0, 0}, '{1, 10} };
  item_t s;
  integer i;

  function void show(string tag);
    $display("%s %0d: %0d %0d, %0d %0d", tag, q.size(), q[0].x, q[0].y, q[1].x, q[1].y);
  endfunction

  initial begin
    s = '{5, 6};
    i = 7;
    q[i] = s;
    show("high");
    i = -1;
    q[i] = s;
    show("negative");
    i = 'x;
    q[i] = s;
    show("unknown");
  end
endmodule
