// Class handles have == but not <, so unique needs a with clause (7.12.1, 8.4).
class Box;
  int id;
endclass

module top;
  Box h[2];
  Box r[$];
  initial begin
    foreach (h[i]) h[i] = new;
    r = h.unique();
    $display("size %0d", r.size());
  end
endmodule
