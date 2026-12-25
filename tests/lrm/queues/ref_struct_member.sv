// 7.10.3, 13.5.2: a reference to a member of a struct element follows the element to
// its new index.
module top;
  typedef struct {
    int n;
    int m;
  } item_t;

  item_t q[$] = '{ '{1, 2}, '{3, 4} };

  function automatic void change(ref int r);
    q.push_front('{5, 6});
    r = 99;
  endfunction

  initial begin
    change(q[0].m);
    $write("%0d:", q.size());
    for (int i = 0; i < q.size(); i++) $write(" (%0d %0d)", q[i].n, q[i].m);
    $write("\n");
  end
endmodule
