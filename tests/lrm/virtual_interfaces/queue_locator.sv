// The iterator of a locator method is a handle: it can be compared and its
// members read.
interface bus;
  int id = 0;
endinterface

module top;
  bus a();
  bus b();
  bus c();
  virtual bus q[$];
  virtual bus v;
  int r[$];

  initial begin
    a.id = 7;
    b.id = 8;
    c.id = 9;
    q.push_back(a);
    q.push_back(b);
    q.push_back(c);
    r = q.find_first_index with (item.id == 8);
    $display("by member %0d", r[0]);
    v = c;
    r = q.find_first_index with (item == v);
    $display("by handle %0d", r[0]);
  end
endmodule
