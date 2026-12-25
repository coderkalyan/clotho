// 7.4.5, Table 7-1, 13.5.1, 11.4.5: a nonexistent structure element has the value of the
// table as an argument, as a function result and as an operand of ==.
module test;
  typedef struct {
    integer x;
    integer y;
  } rec_t;
  rec_t d[];
  rec_t r, zero;
  int i;
  function automatic void show(string label, rec_t v);
    $display("%s %0d %0d", label, v.x, v.y);
  endfunction
  function automatic rec_t get(int k);
    return d[k];
  endfunction
  initial begin
    d = '{'{0, 0}, '{1, 10}};
    zero = '{0, 0};
    i = 7;
    show("argument", d[i]);
    r = '{5, 6};
    r = get(i);
    show("result", r);
    $display("== %b", d[i] == zero);
  end
endmodule
