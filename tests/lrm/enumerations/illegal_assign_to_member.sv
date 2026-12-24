// 6.19: a member is a constant and cannot be assigned, even a value of its own type.
module top;
  enum {A, B} v;
  initial begin
    A = B;
    $display("done");
  end
endmodule
