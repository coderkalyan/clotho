// 7.10.1, Table 7-1, 13.5.1, 11.4.5: a nonexistent struct element has the value of the
// table as an argument, as a function result and as an operand of ==.
module top;
  typedef struct {
    integer x;
    integer y;
  } item_t;

  item_t q[$] = '{ '{0, 0}, '{1, 10} };
  item_t s, zero;
  int i;

  function automatic void show(string tag, item_t v);
    $display("%s %0d %0d", tag, v.x, v.y);
  endfunction

  function automatic item_t get(int k);
    return q[k];
  endfunction

  initial begin
    zero = '{0, 0};
    i = 7;
    show("argument", q[i]);
    s = '{5, 6};
    s = get(i);
    show("result", s);
    $display("== %b", q[i] == zero);
  end
endmodule
