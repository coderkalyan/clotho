// 7.10.2.3, 13.4.1: delete() is a void function. It does not return the item it
// removes and cannot be used in an expression.
module top;
  int q[$] = {1, 2};
  int v;

  initial begin
    v = q.delete(0);
    $display("%0d", v);
  end
endmodule
