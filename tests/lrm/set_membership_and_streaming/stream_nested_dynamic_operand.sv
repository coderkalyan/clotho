// 11.4.14.1: dynamic items inside the elements of another array contribute the bits they hold now.
module top;
  typedef struct {
    byte tag;
    byte body [];
  } item_t;
  item_t item;
  item_t items [$];
  byte jagged [2][$];
  byte q [$];
  initial begin
    item.tag = 8'h01;
    item.body = '{8'hA1, 8'hA2};
    items.push_back(item);
    item.tag = 8'h02;
    item.body.delete();
    items.push_back(item);
    jagged[0] = '{8'h31};
    jagged[1] = '{8'h41, 8'h42};
    q = {>>{items, jagged}};
    $write("%0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
