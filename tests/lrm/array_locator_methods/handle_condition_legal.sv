// The legal twin of handle_condition: a comparison with null (7.12.1).
class Box;
  int id;
endclass

module top;
  Box h[2];
  Box r[$];
  initial begin
    h[1] = new;
    r = h.find(x) with (x != null);
    $display("size %0d", r.size());
  end
endmodule
