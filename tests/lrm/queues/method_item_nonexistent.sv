// 7.10.2.2, 7.10.2.7, 7.4.5, Table 7-1: a nonexistent struct element of any kind of array
// can be the item of push_back() and insert(). The item added has the value of the table.
module top;
  typedef struct {
    integer x;
    integer y;
  } item_t;

  item_t a[2] = '{ '{1, 2}, '{3, 4} };
  item_t d[] = '{ '{5, 6} };
  item_t src[$] = '{ '{7, 8} };
  item_t q[$];
  integer i;

  function void show(string tag);
    $write("%s %0d:", tag, q.size());
    for (int k = 0; k < q.size(); k++) $write(" (%0d %0d)", q[k].x, q[k].y);
    $write("\n");
  endfunction

  initial begin
    i = 7;
    q.push_back(a[i]);
    q.push_back(d[i]);
    q.push_back(src[i]);
    show("push_back");
    q.delete();
    i = 'x;
    q.insert(0, a[i]);
    q.insert(0, d[i]);
    q.insert(0, src[i]);
    show("insert");
  end
endmodule
