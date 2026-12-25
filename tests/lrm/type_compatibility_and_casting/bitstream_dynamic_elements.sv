// A dynamically sized destination gets as many elements as the stream holds, each filled in turn.
module top;
  typedef struct {shortint a; byte b;} item_t;
  typedef item_t items_t [];
  byte src [$];
  items_t items;
  initial begin
    src = '{1, 2, 3, 4, 5, 6};
    items = items_t'(src);
    $display("size %0d", items.size());
    foreach (items[i]) $display("%h %h", items[i].a, items[i].b);
  end
endmodule
