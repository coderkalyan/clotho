// 6.19, 23.9: members declared in a block hide those of the same name outside it, there only.
module top;
  enum {A = 1, B} v;
  initial begin
    begin
      enum {B = 10, C} v;
      v = C;
      $display("inside %0d %0d %0d %s", A, B, v, v.name());
    end
    v = B;
    $display("outside %0d %0d %s", A, v, v.name());
  end
endmodule
