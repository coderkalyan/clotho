// 10.9.1: every element shall be covered; the key 2 makes three elements and leaves 0 and 1 without
// a value.
module top;
  int d [];
  initial begin
    d = '{2:5};
    $display("%0d", d.size());
  end
endmodule
