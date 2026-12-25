// The legal twin of handle_unique_without_with: the expression is an int (7.12.1).
class Box;
  int id;
endclass

module top;
  Box h[2];
  Box r[$];
  initial begin
    foreach (h[i]) h[i] = new;
    r = h.unique(x) with (x.id);
    $display("size %0d", r.size());
  end
endmodule
