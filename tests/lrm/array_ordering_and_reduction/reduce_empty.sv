// 7.12.3: reducing no elements gives the operation's identity, in the result's type.
module top;
  logic [3:0] e[$];
  initial begin
    $display("sum %b", e.sum());
    $display("product %b", e.product());
    $display("and %b", e.and());
    $display("or %b", e.or());
    $display("xor %b", e.xor());
    $display("and with int %0d", e.and() with (int'(item)));
  end
endmodule
