// The iterator is called item only if no other name is given (7.12).
module top;
  int item = 2;
  int q[$] = '{1, 2, 3};
  int r[$];
  initial begin
    r = q.find_first_index() with (item == 3);
    $display("default name: size %0d index %0d", r.size(), r[0]);
    r = q.find_first_index(x) with (x == item);
    $display("other name: size %0d index %0d", r.size(), r[0]);
  end
endmodule
